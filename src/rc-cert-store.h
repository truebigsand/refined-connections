/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <glib.h>

G_BEGIN_DECLS

typedef struct
{
  gchar *fingerprint;
  gchar *subject;
  gchar *issuer;
  gchar *added;
} RcCertRecord;

void rc_cert_record_clear (RcCertRecord *record);

/* Trust-on-first-use store for RDP server certificate fingerprints.
 * File format: GKeyFile, group "<host>:<port>", keys fingerprint/subject/issuer/added. */
typedef struct _RcCertStore RcCertStore;

RcCertStore *rc_cert_store_new (void);
RcCertStore *rc_cert_store_new_for_path (const gchar *path);
void rc_cert_store_free (RcCertStore *store);

gboolean rc_cert_store_lookup (RcCertStore *store,
                               const gchar *host,
                               guint16      port,
                               RcCertRecord *record);

gboolean rc_cert_store_save (RcCertStore *store,
                             const gchar *host,
                             guint16      port,
                             const gchar *fingerprint,
                             const gchar *subject,
                             const gchar *issuer);

gboolean rc_cert_store_remove (RcCertStore *store,
                               const gchar *host,
                               guint16      port);

G_END_DECLS
