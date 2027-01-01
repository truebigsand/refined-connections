/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <glib/gstdio.h>

#include <freerdp/channels/cliprdr.h>
#include <freerdp/client/cliprdr.h>
#include <freerdp/utils/cliprdr_utils.h>
#include <winpr/file.h>
#include <winpr/shell.h>
#include <winpr/user.h>

#include "rdp-clipboard.h"

#define RC_CLIP_FORMAT_FILES 0xC000u
#define RC_CLIP_FILE_NAME "FileGroupDescriptorW"
#define RC_CLIP_DOWNLOAD_CHUNK (512u * 1024u)

typedef enum
{
  PENDING_NONE = 0,
  PENDING_TEXT,
  PENDING_FILE_LIST,
} PendingType;

typedef struct
{
  gchar *name;
  gchar *dest_path;
  guint64 size;
  guint64 written;
  FILE *fp;
  gboolean skipped; /* directory or unsupported entry */
  gboolean done;
} IncomingFile;

struct _RcRdpClipboard
{
  CliprdrClientContext *ctx;
  RcRdpClipboardTextFunc text_func;
  RcRdpClipboardFilesFunc files_func;
  gpointer user_data;

  gboolean monitor_ready;
  gboolean caps_received;
  gboolean server_file_clip;

  /* Local clipboard (cached for serving server requests). */
  gchar *local_text;
  gchar **local_files;

  /* Outgoing request state (server data we asked for). */
  PendingType pending_type;
  guint32 pending_format;

  /* Incoming file download state. */
  IncomingFile *incoming;
  guint n_incoming;
  guint cur_index;
  guint32 download_stream_id;
  gboolean downloading;
  gchar *incoming_dir;
};

static void reset_download (RcRdpClipboard *cb);

static void
clear_server_state (RcRdpClipboard *cb)
{
  g_clear_pointer (&cb->incoming, g_free);
  cb->n_incoming = 0;
  cb->cur_index = 0;
  cb->downloading = FALSE;
  cb->pending_type = PENDING_NONE;
  cb->pending_format = 0;
}

static void
remove_dir_recursive (const gchar *path)
{
  GDir *dir;
  const gchar *name;

  if (path == NULL)
    return;

  dir = g_dir_open (path, 0, NULL);
  if (dir == NULL)
    {
      g_unlink (path);
      return;
    }

  while ((name = g_dir_read_name (dir)) != NULL)
    {
      g_autofree gchar *child = g_build_filename (path, name, NULL);

      remove_dir_recursive (child);
    }
  g_dir_close (dir);
  g_rmdir (path);
}

static void
reset_download (RcRdpClipboard *cb)
{
  if (cb->incoming != NULL)
    {
      for (guint i = 0; i < cb->n_incoming; i++)
        {
          if (cb->incoming[i].fp != NULL)
            {
              fclose (cb->incoming[i].fp);
              cb->incoming[i].fp = NULL;
            }
          g_clear_pointer (&cb->incoming[i].name, g_free);
          g_clear_pointer (&cb->incoming[i].dest_path, g_free);
        }
      g_clear_pointer (&cb->incoming, g_free);
    }
  cb->n_incoming = 0;
  cb->cur_index = 0;
  cb->downloading = FALSE;

  if (cb->incoming_dir != NULL)
    {
      remove_dir_recursive (cb->incoming_dir);
      g_clear_pointer (&cb->incoming_dir, g_free);
    }
}

/* ------------------------------------------------------------------------- */
/* Wire helpers                                                              */
/* ------------------------------------------------------------------------- */

static UINT
send_capabilities (RcRdpClipboard *cb)
{
  CLIPRDR_GENERAL_CAPABILITY_SET general = { 0 };
  CLIPRDR_CAPABILITIES caps = { 0 };

  if (cb->ctx == NULL || cb->ctx->ClientCapabilities == NULL)
    return CHANNEL_RC_NOT_INITIALIZED;

  general.capabilitySetType = CB_CAPSTYPE_GENERAL;
  general.capabilitySetLength = CB_CAPSTYPE_GENERAL_LEN;
  general.version = CB_CAPS_VERSION_2;
  general.generalFlags = CB_USE_LONG_FORMAT_NAMES | CB_STREAM_FILECLIP_ENABLED |
                         CB_FILECLIP_NO_FILE_PATHS;
  caps.cCapabilitiesSets = 1;
  caps.capabilitySets = (CLIPRDR_CAPABILITY_SET *) &general;

  return cb->ctx->ClientCapabilities (cb->ctx, &caps);
}

static UINT
send_format_list_response (RcRdpClipboard *cb,
                           gboolean        ok)
{
  CLIPRDR_FORMAT_LIST_RESPONSE response = { 0 };

  if (cb->ctx == NULL || cb->ctx->ClientFormatListResponse == NULL)
    return CHANNEL_RC_NOT_INITIALIZED;

  response.common.msgType = CB_FORMAT_LIST_RESPONSE;
  response.common.msgFlags = ok ? CB_RESPONSE_OK : CB_RESPONSE_FAIL;

  return cb->ctx->ClientFormatListResponse (cb->ctx, &response);
}

static UINT
send_format_data_request (RcRdpClipboard *cb,
                          guint32         format_id)
{
  CLIPRDR_FORMAT_DATA_REQUEST request = { 0 };

  if (cb->ctx == NULL || cb->ctx->ClientFormatDataRequest == NULL)
    return CHANNEL_RC_NOT_INITIALIZED;

  request.common.msgType = CB_FORMAT_DATA_REQUEST;
  request.common.dataLen = 4;
  request.requestedFormatId = format_id;

  return cb->ctx->ClientFormatDataRequest (cb->ctx, &request);
}

static UINT
send_format_data_response (RcRdpClipboard *cb,
                           const BYTE     *data,
                           UINT32          len)
{
  CLIPRDR_FORMAT_DATA_RESPONSE response = { 0 };

  if (cb->ctx == NULL || cb->ctx->ClientFormatDataResponse == NULL)
    return CHANNEL_RC_NOT_INITIALIZED;

  response.common.msgType = CB_FORMAT_DATA_RESPONSE;
  response.common.msgFlags = data != NULL ? CB_RESPONSE_OK : CB_RESPONSE_FAIL;
  response.common.dataLen = data != NULL ? len : 0;
  response.requestedFormatData = data;

  return cb->ctx->ClientFormatDataResponse (cb->ctx, &response);
}

static UINT
send_file_contents_response (RcRdpClipboard *cb,
                             guint32         stream_id,
                             const BYTE     *data,
                             UINT32          len)
{
  CLIPRDR_FILE_CONTENTS_RESPONSE response = { 0 };

  if (cb->ctx == NULL || cb->ctx->ClientFileContentsResponse == NULL)
    return CHANNEL_RC_NOT_INITIALIZED;

  response.common.msgType = CB_FILECONTENTS_RESPONSE;
  response.common.msgFlags = data != NULL ? CB_RESPONSE_OK : CB_RESPONSE_FAIL;
  response.common.dataLen = data != NULL ? len : 0;
  response.streamId = stream_id;
  response.cbRequested = data != NULL ? len : 0;
  response.requestedData = data;

  return cb->ctx->ClientFileContentsResponse (cb->ctx, &response);
}

static UINT
send_file_contents_request (RcRdpClipboard *cb,
                            guint32         stream_id,
                            guint32         list_index,
                            guint64         offset,
                            UINT32          length)
{
  CLIPRDR_FILE_CONTENTS_REQUEST request = { 0 };

  if (cb->ctx == NULL || cb->ctx->ClientFileContentsRequest == NULL)
    return CHANNEL_RC_NOT_INITIALIZED;

  request.common.msgType = CB_FILECONTENTS_REQUEST;
  request.common.dataLen = 24;
  request.streamId = stream_id;
  request.listIndex = list_index;
  request.dwFlags = FILECONTENTS_RANGE;
  request.nPositionLow = (UINT32) (offset & 0xffffffffu);
  request.nPositionHigh = (UINT32) (offset >> 32);
  request.cbRequested = length;

  return cb->ctx->ClientFileContentsRequest (cb->ctx, &request);
}

static UINT
send_local_format_list (RcRdpClipboard *cb)
{
  CLIPRDR_FORMAT formats[2];
  CLIPRDR_FORMAT_LIST list = { 0 };
  UINT32 n = 0;
  gboolean has_text;
  gboolean has_files;

  if (cb->ctx == NULL || cb->ctx->ClientFormatList == NULL)
    return CHANNEL_RC_NOT_INITIALIZED;

  has_text = cb->local_text != NULL && cb->local_text[0] != '\0';
  has_files = cb->server_file_clip && cb->local_files != NULL &&
              cb->local_files[0] != NULL;

  memset (formats, 0, sizeof (formats));
  if (has_text)
    {
      formats[n].formatId = CF_UNICODETEXT;
      formats[n].formatName = NULL;
      n++;
    }
  if (has_files)
    {
      formats[n].formatId = RC_CLIP_FORMAT_FILES;
      formats[n].formatName = (char *) RC_CLIP_FILE_NAME;
      n++;
    }

  list.common.msgType = CB_FORMAT_LIST;
  list.numFormats = n;
  list.formats = n > 0 ? formats : NULL;

  g_debug ("Clipboard: send ClientFormatList text=%s files=%s",
           has_text ? "yes" : "no", has_files ? "yes" : "no");

  return cb->ctx->ClientFormatList (cb->ctx, &list);
}

/* ------------------------------------------------------------------------- */
/* Incoming (server -> client) data                                          */
/* ------------------------------------------------------------------------- */

static gchar *
decode_unicode_text (const BYTE *data,
                     gsize       len)
{
  gsize n = len / 2;
  g_autofree gunichar2 *wstr = NULL;
  gsize wlen = 0;
  gchar *out;

  if (n == 0)
    return NULL;

  wstr = g_new (gunichar2, n);
  for (gsize i = 0; i < n; i++)
    wstr[i] = (gunichar2) (data[2 * i] | ((guint16) data[2 * i + 1] << 8));

  while (wlen < n && wstr[wlen] != 0)
    wlen++;

  out = g_utf16_to_utf8 (wstr, (glong) wlen, NULL, NULL, NULL);
  if (out == NULL)
    return NULL;

  /* Some clients send literal NULs or nothing useful; drop empty results. */
  if (out[0] == '\0')
    {
      g_free (out);
      return NULL;
    }

  return out;
}

static gchar *
decode_ansi_text (const BYTE *data,
                  gsize       len)
{
  gsize n = len;

  while (n > 0 && data[n - 1] == 0)
    n--;
  if (n == 0)
    return NULL;

  return g_convert ((const gchar *) data, (gssize) n, "UTF-8", "WINDOWS-1252",
                    NULL, NULL, NULL);
}

static gchar *
sanitize_file_name (const gchar *name,
                    guint        index)
{
  g_autofree gchar *base = NULL;
  gchar *clean;

  if (name == NULL || name[0] == '\0')
    return g_strdup_printf ("file-%u", index + 1);

  base = g_path_get_basename (name);
  if (base[0] == '\0' || g_strcmp0 (base, ".") == 0 || g_strcmp0 (base, "..") == 0 ||
      g_strcmp0 (base, "/") == 0)
    {
      g_free (base);
      base = g_strdup_printf ("file-%u", index + 1);
    }

  clean = g_strdup (base);
  for (gchar *p = clean; *p != '\0'; p++)
    {
      if (*p == '/' || *p == '\\')
        *p = '_';
    }

  if (clean[0] == '\0')
    {
      g_free (clean);
      return g_strdup_printf ("file-%u", index + 1);
    }

  return clean;
}

static void download_advance (RcRdpClipboard *cb);

static void
download_finish (RcRdpClipboard *cb)
{
  GPtrArray *paths = g_ptr_array_new_with_free_func (g_free);
  gchar **strv;

  for (guint i = 0; i < cb->n_incoming; i++)
    {
      IncomingFile *f = &cb->incoming[i];

      if (!f->skipped && f->done && f->dest_path != NULL)
        g_ptr_array_add (paths, g_strdup (f->dest_path));
    }

  g_ptr_array_add (paths, NULL);
  strv = (gchar **) g_ptr_array_free (paths, FALSE);
  cb->downloading = FALSE;

  g_debug ("Clipboard: remote files ready (%u)", strv[0] != NULL ? g_strv_length (strv) : 0);
  if (strv[0] != NULL && cb->files_func != NULL)
    cb->files_func (strv, cb->user_data);

  g_free (strv);
}

static void
download_advance (RcRdpClipboard *cb)
{
  while (cb->cur_index < cb->n_incoming)
    {
      IncomingFile *f = &cb->incoming[cb->cur_index];
      UINT32 chunk;
      UINT rc;

      if (f->skipped || f->done)
        {
          cb->cur_index++;
          continue;
        }

      if (f->size == 0)
        {
          if (g_file_set_contents (f->dest_path, "", 0, NULL))
            f->done = TRUE;
          else
            f->skipped = TRUE;
          cb->cur_index++;
          continue;
        }

      if (f->fp == NULL)
        {
          f->fp = g_fopen (f->dest_path, "wb");
          if (f->fp == NULL)
            {
              g_warning ("Failed to create download file %s", f->dest_path);
              f->skipped = TRUE;
              cb->cur_index++;
              continue;
            }
        }

      chunk = (UINT32) MIN ((guint64) RC_CLIP_DOWNLOAD_CHUNK, f->size - f->written);
      cb->download_stream_id++;
      rc = send_file_contents_request (cb, cb->download_stream_id,
                                       cb->cur_index, f->written, chunk);
      if (rc != CHANNEL_RC_OK)
        {
          g_warning ("FileContentsRequest failed: %u", (guint) rc);
          reset_download (cb);
          return;
        }
      return;
    }

  download_finish (cb);
}

static void
on_file_list_data (RcRdpClipboard *cb,
                   const BYTE     *data,
                   UINT32          len)
{
  FILEDESCRIPTORW *descs = NULL;
  UINT32 count = 0;
  UINT rc;
  g_autofree gchar *base = NULL;
  g_autofree gchar *dir_name = NULL;

  rc = cliprdr_parse_file_list (data, len, &descs, &count);
  if (rc != 0 || descs == NULL || count == 0)
    {
      g_warning ("Failed to parse packed file list (rc=%u count=%u)", (guint) rc, count);
      free (descs);
      return;
    }

  reset_download (cb);

  base = g_build_filename (g_get_user_runtime_dir (), "refined-connections", NULL);
  if (g_mkdir_with_parents (base, 0700) != 0)
    {
      g_warning ("Failed to create clipboard runtime directory %s", base);
      free (descs);
      return;
    }

  dir_name = g_strdup_printf ("clipboard-%" G_GINT64_FORMAT, g_get_real_time ());
  cb->incoming_dir = g_build_filename (base, dir_name, NULL);
  if (g_mkdir_with_parents (cb->incoming_dir, 0700) != 0)
    {
      g_warning ("Failed to create clipboard download directory %s", cb->incoming_dir);
      g_clear_pointer (&cb->incoming_dir, g_free);
      free (descs);
      return;
    }

  cb->incoming = g_new0 (IncomingFile, count);
  cb->n_incoming = count;
  cb->cur_index = 0;
  cb->downloading = TRUE;

  for (UINT32 i = 0; i < count; i++)
    {
      const FILEDESCRIPTORW *d = &descs[i];
      IncomingFile *f = &cb->incoming[i];
      g_autofree gchar *raw_name = NULL;
      g_autofree gchar *safe_name = NULL;
      gsize wlen = 0;

      while (wlen < G_N_ELEMENTS (d->cFileName) && d->cFileName[wlen] != 0)
        wlen++;
      raw_name = g_utf16_to_utf8 ((const gunichar2 *) d->cFileName, (glong) wlen,
                                  NULL, NULL, NULL);
      safe_name = sanitize_file_name (raw_name, i);
      f->name = g_strdup (safe_name);
      f->dest_path = g_build_filename (cb->incoming_dir, safe_name, NULL);
      f->size = ((guint64) d->nFileSizeHigh << 32) | d->nFileSizeLow;

      if ((d->dwFlags & FD_ATTRIBUTES) != 0 &&
          (d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        {
          f->skipped = TRUE;
          continue;
        }

      /* Avoid path collisions from duplicate names. */
      for (UINT32 j = 0; j < i; j++)
        {
          if (cb->incoming[j].dest_path != NULL &&
              g_strcmp0 (cb->incoming[j].dest_path, f->dest_path) == 0)
            {
              g_autofree gchar *alt = g_strdup_printf ("%u-%s", i, safe_name);

              g_free (f->dest_path);
              f->dest_path = g_build_filename (cb->incoming_dir, alt, NULL);
              break;
            }
        }
    }

  free (descs);
  g_debug ("Clipboard: downloading %u remote file(s)", cb->n_incoming);
  download_advance (cb);
}

/* ------------------------------------------------------------------------- */
/* Callbacks from the cliprdr channel (worker thread)                        */
/* ------------------------------------------------------------------------- */

static void
maybe_send_initial_format_list (RcRdpClipboard *cb)
{
  if (!cb->monitor_ready || !cb->caps_received || cb->ctx == NULL)
    return;

  send_local_format_list (cb);
}

static UINT
on_monitor_ready (CliprdrClientContext       *ctx,
                  const CLIPRDR_MONITOR_READY *monitor_ready)
{
  RcRdpClipboard *cb = ctx->custom;

  (void) monitor_ready;
  if (cb == NULL)
    return CHANNEL_RC_OK;

  cb->monitor_ready = TRUE;
  g_debug ("Clipboard: MonitorReady");
  send_capabilities (cb);
  maybe_send_initial_format_list (cb);

  return CHANNEL_RC_OK;
}

static UINT
on_server_capabilities (CliprdrClientContext        *ctx,
                        const CLIPRDR_CAPABILITIES  *caps)
{
  RcRdpClipboard *cb = ctx->custom;

  if (cb == NULL)
    return CHANNEL_RC_OK;

  cb->caps_received = TRUE;
  for (UINT32 i = 0; i < caps->cCapabilitiesSets; i++)
    {
      const CLIPRDR_CAPABILITY_SET *set = &caps->capabilitySets[i];

      if (set->capabilitySetType == CB_CAPSTYPE_GENERAL)
        {
          const CLIPRDR_GENERAL_CAPABILITY_SET *general =
            (const CLIPRDR_GENERAL_CAPABILITY_SET *) set;

          cb->server_file_clip = (general->generalFlags & CB_STREAM_FILECLIP_ENABLED) != 0;
        }
    }

  g_debug ("Clipboard: ServerCapabilities file_clip=%s",
           cb->server_file_clip ? "yes" : "no");

  maybe_send_initial_format_list (cb);

  return CHANNEL_RC_OK;
}

static UINT
on_server_format_list (CliprdrClientContext     *ctx,
                       const CLIPRDR_FORMAT_LIST *list)
{
  RcRdpClipboard *cb = ctx->custom;
  UINT32 text_id = 0;
  UINT32 text_alt_id = 0;
  UINT32 files_id = 0;

  if (cb == NULL)
    return CHANNEL_RC_OK;

  reset_download (cb);
  cb->pending_type = PENDING_NONE;
  cb->pending_format = 0;

  for (UINT32 i = 0; i < list->numFormats; i++)
    {
      const CLIPRDR_FORMAT *f = &list->formats[i];

      if (f->formatId == CF_UNICODETEXT)
        text_id = f->formatId;
      else if (f->formatId == CF_TEXT)
        text_alt_id = f->formatId;
      else if (f->formatName != NULL && g_strcmp0 (f->formatName, RC_CLIP_FILE_NAME) == 0)
        files_id = f->formatId;
    }

  g_debug ("Clipboard: ServerFormatList text_id=%u files_id=0x%x",
           text_id != 0 ? text_id : (text_alt_id != 0 ? text_alt_id : 0), files_id);
  send_format_list_response (cb, TRUE);

  if (files_id != 0 && cb->server_file_clip)
    {
      cb->pending_type = PENDING_FILE_LIST;
      cb->pending_format = files_id;
      send_format_data_request (cb, files_id);
    }
  else if (text_id != 0 || text_alt_id != 0)
    {
      cb->pending_type = PENDING_TEXT;
      cb->pending_format = text_id != 0 ? text_id : text_alt_id;
      send_format_data_request (cb, cb->pending_format);
    }

  return CHANNEL_RC_OK;
}

static UINT
on_server_format_list_response (CliprdrClientContext              *ctx,
                                const CLIPRDR_FORMAT_LIST_RESPONSE *response)
{
  (void) ctx;
  (void) response;

  return CHANNEL_RC_OK;
}

static UINT
on_server_format_data_request (CliprdrClientContext              *ctx,
                               const CLIPRDR_FORMAT_DATA_REQUEST  *request)
{
  RcRdpClipboard *cb = ctx->custom;
  UINT32 id = request->requestedFormatId;

  if (cb == NULL)
    return CHANNEL_RC_OK;

  g_debug ("Clipboard: ServerFormatDataRequest id=0x%x", id);

  if (id == CF_UNICODETEXT && cb->local_text != NULL && cb->local_text[0] != '\0')
    {
      glong chars = 0;
      g_autofree gunichar2 *u16 = NULL;
      UINT rc;

      u16 = g_utf8_to_utf16 (cb->local_text, -1, NULL, &chars, NULL);
      if (u16 == NULL)
        return send_format_data_response (cb, NULL, 0);

      rc = send_format_data_response (cb, (const BYTE *) u16,
                                      (UINT32) ((chars + 1) * sizeof (gunichar2)));
      return rc;
    }

  if (id == RC_CLIP_FORMAT_FILES && cb->local_files != NULL && cb->local_files[0] != NULL)
    {
      guint count = g_strv_length (cb->local_files);
      g_autofree FILEDESCRIPTORW *descs = g_new0 (FILEDESCRIPTORW, count);
      UINT32 n_descs = 0;
      BYTE *data = NULL;
      UINT32 len = 0;
      UINT rc;

      for (guint i = 0; i < count; i++)
        {
          FILEDESCRIPTORW *d = &descs[n_descs];
          g_autofree gchar *base = g_path_get_basename (cb->local_files[i]);
          glong chars = 0;
          g_autofree gunichar2 *u16 = NULL;
          GStatBuf st;

          if (g_stat (cb->local_files[i], &st) != 0 || !S_ISREG (st.st_mode))
            continue;

          u16 = g_utf8_to_utf16 (base, -1, NULL, &chars, NULL);
          if (u16 == NULL || chars <= 0 || chars >= (glong) G_N_ELEMENTS (d->cFileName))
            continue;

          d->dwFlags = FD_FILESIZE | FD_ATTRIBUTES | FD_WRITESTIME | FD_UNICODE;
          d->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
          d->nFileSizeHigh = (DWORD) (((guint64) st.st_size) >> 32);
          d->nFileSizeLow = (DWORD) (((guint64) st.st_size) & 0xffffffffu);
          memcpy (d->cFileName, u16, (gsize) (chars + 1) * sizeof (gunichar2));
          n_descs++;
        }

      if (n_descs == 0)
        return send_format_data_response (cb, NULL, 0);

      rc = cliprdr_serialize_file_list_ex (CB_STREAM_FILECLIP_ENABLED | CB_FILECLIP_NO_FILE_PATHS,
                                           descs, n_descs, &data, &len);
      if (rc != 0 || data == NULL)
        {
          free (data);
          return send_format_data_response (cb, NULL, 0);
        }

      rc = send_format_data_response (cb, data, len);
      free (data);
      return rc;
    }

  return send_format_data_response (cb, NULL, 0);
}

static UINT
on_server_format_data_response (CliprdrClientContext               *ctx,
                                const CLIPRDR_FORMAT_DATA_RESPONSE *response)
{
  RcRdpClipboard *cb = ctx->custom;

  if (cb == NULL)
    return CHANNEL_RC_OK;

  if (cb->pending_type == PENDING_NONE)
    return CHANNEL_RC_OK;

  if ((response->common.msgFlags & CB_RESPONSE_OK) == 0 ||
      response->requestedFormatData == NULL || response->common.dataLen == 0)
    {
      cb->pending_type = PENDING_NONE;
      return CHANNEL_RC_OK;
    }

  if (cb->pending_type == PENDING_TEXT)
    {
      gchar *text;

      if (cb->pending_format == CF_UNICODETEXT)
        text = decode_unicode_text (response->requestedFormatData, response->common.dataLen);
      else
        text = decode_ansi_text (response->requestedFormatData, response->common.dataLen);

      cb->pending_type = PENDING_NONE;
      g_debug ("Clipboard: got remote text len=%zu", text != NULL ? strlen (text) : 0);
      if (text != NULL)
        {
          if (cb->text_func != NULL)
            cb->text_func (text, cb->user_data);
          g_free (text);
        }
    }
  else if (cb->pending_type == PENDING_FILE_LIST)
    {
      cb->pending_type = PENDING_NONE;
      on_file_list_data (cb, response->requestedFormatData, response->common.dataLen);
    }

  return CHANNEL_RC_OK;
}

static UINT
on_server_file_contents_request (CliprdrClientContext               *ctx,
                                 const CLIPRDR_FILE_CONTENTS_REQUEST *request)
{
  RcRdpClipboard *cb = ctx->custom;
  gchar *path;
  FILE *fp;
  UINT rc;

  if (cb == NULL)
    return CHANNEL_RC_OK;

  g_debug ("Clipboard: ServerFileContentsRequest index=%u flags=0x%x cb=%u",
           request->listIndex, request->dwFlags, request->cbRequested);

  if (cb->local_files == NULL || request->listIndex >= g_strv_length (cb->local_files))
    return send_file_contents_response (cb, request->streamId, NULL, 0);

  path = cb->local_files[request->listIndex];
  fp = g_fopen (path, "rb");
  if (fp == NULL)
    return send_file_contents_response (cb, request->streamId, NULL, 0);

  if ((request->dwFlags & FILECONTENTS_SIZE) != 0)
    {
      GStatBuf st;
      UINT64 size = 0;

      if (g_stat (path, &st) != 0)
        {
          fclose (fp);
          return send_file_contents_response (cb, request->streamId, NULL, 0);
        }
      size = (UINT64) st.st_size;
      fclose (fp);
      rc = send_file_contents_response (cb, request->streamId, (const BYTE *) &size,
                                        sizeof (size));
      return rc;
    }

  if ((request->dwFlags & FILECONTENTS_RANGE) != 0)
    {
      guint64 offset = ((guint64) request->nPositionHigh << 32) | request->nPositionLow;
      UINT32 want = request->cbRequested;
      g_autofree BYTE *buf = want > 0 ? g_new (BYTE, want) : NULL;
      size_t nread = 0;

      if (want > 0 && fseeko (fp, (off_t) offset, SEEK_SET) == 0)
        nread = fread (buf, 1, want, fp);
      fclose (fp);

      if (want > 0 && nread == 0)
        return send_file_contents_response (cb, request->streamId, NULL, 0);
      return send_file_contents_response (cb, request->streamId, buf, (UINT32) nread);
    }

  fclose (fp);
  return send_file_contents_response (cb, request->streamId, NULL, 0);
}

static UINT
on_server_file_contents_response (CliprdrClientContext                *ctx,
                                  const CLIPRDR_FILE_CONTENTS_RESPONSE *response)
{
  RcRdpClipboard *cb = ctx->custom;
  IncomingFile *f;

  if (cb == NULL || !cb->downloading || cb->cur_index >= cb->n_incoming)
    return CHANNEL_RC_OK;
  if (response->streamId != cb->download_stream_id)
    return CHANNEL_RC_OK;

  f = &cb->incoming[cb->cur_index];
  if ((response->common.msgFlags & CB_RESPONSE_OK) == 0 || f->fp == NULL)
    {
      g_warning ("Download of %s failed", f->name != NULL ? f->name : "?");
      f->skipped = TRUE;
      if (f->fp != NULL)
        {
          fclose (f->fp);
          f->fp = NULL;
        }
      cb->cur_index++;
      download_advance (cb);
      return CHANNEL_RC_OK;
    }

  if (response->cbRequested > 0 && response->requestedData != NULL)
    {
      if (fwrite (response->requestedData, 1, response->cbRequested, f->fp) !=
          response->cbRequested)
        {
          g_warning ("Short write while downloading %s", f->name != NULL ? f->name : "?");
          fclose (f->fp);
          f->fp = NULL;
          f->skipped = TRUE;
          cb->cur_index++;
          download_advance (cb);
          return CHANNEL_RC_OK;
        }
      f->written += response->cbRequested;
    }

  if (f->written >= f->size || response->cbRequested == 0)
    {
      fclose (f->fp);
      f->fp = NULL;
      f->done = TRUE;
      cb->cur_index++;
    }

  download_advance (cb);

  return CHANNEL_RC_OK;
}

/* ------------------------------------------------------------------------- */
/* Public API                                                                */
/* ------------------------------------------------------------------------- */

RcRdpClipboard *
rc_rdp_clipboard_new (RcRdpClipboardTextFunc  text_func,
                      RcRdpClipboardFilesFunc files_func,
                      gpointer                user_data)
{
  RcRdpClipboard *cb = g_new0 (RcRdpClipboard, 1);

  cb->text_func = text_func;
  cb->files_func = files_func;
  cb->user_data = user_data;

  return cb;
}

void
rc_rdp_clipboard_free (RcRdpClipboard *cb)
{
  if (cb == NULL)
    return;

  reset_download (cb);
  g_clear_pointer (&cb->local_text, g_free);
  g_clear_pointer (&cb->local_files, g_strfreev);
  g_free (cb);
}

void
rc_rdp_clipboard_reset (RcRdpClipboard *cb)
{
  if (cb == NULL)
    return;

  reset_download (cb);
  clear_server_state (cb);
  cb->ctx = NULL;
  cb->monitor_ready = FALSE;
  cb->caps_received = FALSE;
  cb->server_file_clip = FALSE;
}

void
rc_rdp_clipboard_channel_connected (RcRdpClipboard       *cb,
                                    CliprdrClientContext *cliprdr)
{
  if (cb == NULL || cliprdr == NULL)
    return;

  cb->ctx = cliprdr;
  cb->monitor_ready = FALSE;
  cb->caps_received = FALSE;
  cb->server_file_clip = FALSE;
  cliprdr->custom = cb;

  cliprdr->MonitorReady = on_monitor_ready;
  cliprdr->ServerCapabilities = on_server_capabilities;
  cliprdr->ServerFormatList = on_server_format_list;
  cliprdr->ServerFormatListResponse = on_server_format_list_response;
  cliprdr->ServerFormatDataRequest = on_server_format_data_request;
  cliprdr->ServerFormatDataResponse = on_server_format_data_response;
  cliprdr->ServerFileContentsRequest = on_server_file_contents_request;
  cliprdr->ServerFileContentsResponse = on_server_file_contents_response;

  g_debug ("Clipboard channel connected");
}

void
rc_rdp_clipboard_channel_disconnected (RcRdpClipboard *cb)
{
  if (cb == NULL)
    return;

  rc_rdp_clipboard_reset (cb);
  g_debug ("Clipboard channel disconnected");
}

void
rc_rdp_clipboard_set_local (RcRdpClipboard *cb,
                            const gchar    *text,
                            gchar * const  *files)
{
  GPtrArray *kept;

  if (cb == NULL)
    return;

  g_free (cb->local_text);
  cb->local_text = (text != NULL && text[0] != '\0') ? g_strdup (text) : NULL;

  g_strfreev (cb->local_files);
  cb->local_files = NULL;

  kept = g_ptr_array_new_with_free_func (g_free);
  if (files != NULL)
    {
      for (guint i = 0; files[i] != NULL; i++)
        {
          if (g_file_test (files[i], G_FILE_TEST_IS_REGULAR))
            g_ptr_array_add (kept, g_strdup (files[i]));
        }
    }
  g_ptr_array_add (kept, NULL);
  cb->local_files = (gchar **) g_ptr_array_free (kept, FALSE);

  maybe_send_initial_format_list (cb);
}
