/* vim: set et ts=8 sw=8: */
/*
 * Geoclue is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free
 * Software Foundation; either version 2 of the License, or (at your option)
 * any later version.
 *
 * Geoclue is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along
 * with Geoclue; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
 *
 */

#include "gclue-wps.h"
#include "gclue-wps-ichnaea.h"
#include "gclue-wps-yandex.h"

typedef struct _GClueWpsPrivate GClueWpsPrivate;

struct _GClueWpsCallbacks {
        gclue_wps_create_query_cb create_query;
        gclue_wps_parse_response_cb parse_response;
        gclue_wps_create_submit_query_cb create_submit_query;
};

struct _GClueWpsPrivate
{
        GClueWifi *wifi;

        GClue3GTower tower;
        gboolean tower_valid;
        gboolean tower_submitted;

        gboolean bss_submitted;

        struct _GClueWpsCallbacks cb;
};
G_DEFINE_TYPE_WITH_PRIVATE (GClueWps, gclue_wps, G_TYPE_OBJECT)

typedef GClueWps *    (*gclue_wps_get_singleton_cb)    (void);

typedef struct _GClueWpsProvider GClueWpsProvider;
struct _GClueWpsProvider
{
        const gchar *name;
        gclue_wps_get_singleton_cb get_wps;
};

static const char *
radiotypes[GCLUE_TOWER_TEC_MAX_VALID + 1] = {
        [GCLUE_TOWER_TEC_2G] = "gsm",
        [GCLUE_TOWER_TEC_3G] = "wcdma",
        [GCLUE_TOWER_TEC_4G] = "lte",
};

static guint
variant_to_string (GVariant *variant, guint max_len, char *ret)
{
        guint i;
        guint len;

        len = g_variant_n_children (variant);
        if (len == 0)
                return 0;
        g_return_val_if_fail (len <= max_len, 0);
        ret[len] = '\0';

        for (i = 0; i < len; i++)
                g_variant_get_child (variant,
                                     i,
                                     "y",
                                     &ret[i]);

        return len;
}

guint
gclue_wps_get_ssid_from_bss (WPABSS *bss, char *ssid)
{
        GVariant *variant = wpa_bss_get_ssid (bss);
        if (variant == NULL)
                return 0;

        return variant_to_string (variant, MAX_SSID_LEN, ssid);
}

gboolean
gclue_wps_get_bssid_from_bss (WPABSS *bss, char *bssid)
{
        GVariant *variant;
        char raw_bssid[BSSID_LEN + 1] = { 0 };
        guint raw_len, i;

        variant = wpa_bss_get_bssid (bss);
        if (variant == NULL)
                return FALSE;

        raw_len = variant_to_string (variant, BSSID_LEN, raw_bssid);
        g_return_val_if_fail (raw_len == BSSID_LEN, FALSE);

        for (i = 0; i < BSSID_LEN; i++) {
                unsigned char c = (unsigned char) raw_bssid[i];

                if (i == BSSID_LEN - 1) {
                        g_snprintf (bssid + (i * 3), 3, "%02x", c);
                } else {
                        g_snprintf (bssid + (i * 3), 4, "%02x:", c);
                }
        }

        return TRUE;
}

gboolean
gclue_wps_should_ignore_bss (WPABSS *bss)
{
        char ssid[MAX_SSID_LEN + 1] = { 0 };
        char bssid[BSSID_STR_LEN + 1] = { 0 };
        guint len;

        if (!gclue_wps_get_bssid_from_bss (bss, bssid)) {
                g_debug ("Ignoring WiFi AP with unknown BSSID..");
                return TRUE;
        }

        len = gclue_wps_get_ssid_from_bss (bss, ssid);
        if (len == 0 || g_str_has_suffix (ssid, "_nomap")) {
                g_debug ("SSID for WiFi AP '%s' missing or has '_nomap' suffix."
                         ", Ignoring..",
                         bssid);
                return TRUE;
        }

        return FALSE;
}

guint
gclue_wps_get_non_ignored_bss_number (GList *bss_list)
{
        GList *iter;
        guint n_non_ignored_bsss = 0;

        for (iter = bss_list; iter != NULL; iter = iter->next) {
                WPABSS *bss = WPA_BSS (iter->data);

                if (gclue_wps_should_ignore_bss (bss))
                        continue;

                n_non_ignored_bsss++;
        }
        return n_non_ignored_bsss;
}

gboolean
gclue_wps_tower_identical (const GClue3GTower *t1,
                           const GClue3GTower *t2)
{
        return g_strcmp0 (t1->opc, t2->opc) == 0 && t1->lac == t2->lac &&
               t1->cell_id == t2->cell_id && t1->tec == t2->tec;
}

SoupMessage *
gclue_wps_create_query (GClueWps  *self,
                        const char *url,
                        gboolean skip_tower,
                        gboolean skip_bss,
                        const char **query_data_description,
                        GError      **error)
{
        GClueWpsPrivate *priv;

        g_return_val_if_fail (GCLUE_IS_WPS (self), NULL);
        priv = gclue_wps_get_instance_private (self);
        if (!priv->cb.create_query) {
                g_set_error_literal (error,
                                     G_IO_ERROR,
                                     G_IO_ERROR_NOT_SUPPORTED,
                                     "create query isn't supported by selected provider");
                return NULL;
        }

        return priv->cb.create_query (self, url, skip_tower, skip_bss,
                                      query_data_description, error);
}

GClueLocation *
gclue_wps_parse_response (GClueWps *self,
                          const char *json,
                          const char *location_description,
                          GError    **error)
{
        GClueWpsPrivate *priv;

        g_return_val_if_fail (GCLUE_IS_WPS (self), NULL);
        priv = gclue_wps_get_instance_private (self);
        if (!priv->cb.parse_response) {
                g_set_error_literal (error,
                                     G_IO_ERROR,
                                     G_IO_ERROR_NOT_SUPPORTED,
                                     "parse response isn't supported by selected provider");
                return NULL;
        }

        return priv->cb.parse_response (self, json, location_description, error);
}

SoupMessage *
gclue_wps_create_submit_query (GClueWps  *self,
                               const char    *url,
                               GClueLocation *location,
                               GError       **error)
{
        GClueWpsPrivate *priv;

        g_return_val_if_fail (GCLUE_IS_WPS (self), NULL);
        priv = gclue_wps_get_instance_private (self);
        if (!priv->cb.create_submit_query) {
                g_set_error_literal (error,
                                     G_IO_ERROR,
                                     G_IO_ERROR_NOT_SUPPORTED,
                                     "create submit query isn't supported by selected provider");
                return NULL;
        }

        return priv->cb.create_submit_query (self, url, location, error);
}

gboolean
gclue_wps_parse_submit_response (GClueWps *self,
                                 const char *response_contents,
                                 gint status_code,
                                 GError    **error)
{
        g_return_val_if_fail (GCLUE_IS_WPS (self), FALSE);
        return status_code == SOUP_STATUS_OK;
}


static void
gclue_wps_finalize (GObject *object)
{
        GClueWpsPrivate *priv = gclue_wps_get_instance_private (GCLUE_WPS (object));

        g_clear_weak_pointer (&priv->wifi);

        G_OBJECT_CLASS (gclue_wps_parent_class)->finalize (object);
}

static void
gclue_wps_init (GClueWps *self)
{
        GClueWpsPrivate *priv = gclue_wps_get_instance_private (self);
        priv->wifi = NULL;
        priv->tower_valid = FALSE;
        priv->bss_submitted = FALSE;

        priv->cb.create_query = NULL;
        priv->cb.parse_response = NULL;
        priv->cb.create_submit_query = NULL;
}

static void
gclue_wps_class_init (GClueWpsClass *klass)
{
        GObjectClass *object_class = G_OBJECT_CLASS (klass);

        object_class->finalize = gclue_wps_finalize;
}

void
gclue_wps_set_callbacks (GClueWps *self,
                         gclue_wps_create_query_cb create_query,
                         gclue_wps_parse_response_cb parse_response,
                         gclue_wps_create_submit_query_cb create_submit_query)
{
        GClueWpsPrivate *priv;

        g_return_if_fail (GCLUE_IS_WPS (self));
        priv = gclue_wps_get_instance_private (self);
        priv->cb.create_query = create_query;
        priv->cb.parse_response = parse_response;
        priv->cb.create_submit_query = create_submit_query;
}

void
gclue_wps_set_wifi (GClueWps *self,
                    GClueWifi *wifi)
{
        GClueWpsPrivate *priv;

        g_return_if_fail (GCLUE_IS_WPS (self));

        priv = gclue_wps_get_instance_private (self);
        if (priv->wifi == wifi)
                return;

        g_clear_weak_pointer (&priv->wifi);

        if (!wifi) {
                return;
        }

        priv->wifi = wifi;
        g_object_add_weak_pointer (G_OBJECT (priv->wifi),
                                   (gpointer) &priv->wifi);
}

GClueWifi *
gclue_wps_get_wifi (GClueWps *self)
{
        GClueWpsPrivate *priv;

        g_return_val_if_fail (GCLUE_IS_WPS (self), NULL);

        priv = gclue_wps_get_instance_private (self);
        return priv->wifi;
}


gboolean
gclue_wps_test_set_wifi (GClueWps *self,
                         GClueWifi *old, GClueWifi *new)
{
        GClueWpsPrivate *priv;

        priv = gclue_wps_get_instance_private (self);
        if (priv->wifi != old)
                return FALSE;

        gclue_wps_set_wifi (self, new);
        return TRUE;
}

void
gclue_wps_set_bss_submitted (GClueWps *self, gboolean val)
{
        GClueWpsPrivate *priv;

        priv = gclue_wps_get_instance_private (self);
        g_return_if_fail (GCLUE_IS_WPS (self));

        priv->bss_submitted = val;
}

gboolean
gclue_wps_get_bss_submitted (GClueWps *self)
{
        GClueWpsPrivate *priv;

        priv = gclue_wps_get_instance_private (self);
        g_return_val_if_fail (GCLUE_IS_WPS (self), FALSE);

        return priv->bss_submitted;
}

void
gclue_wps_set_tower (GClueWps *self,
                     const GClue3GTower *tower)
{
        GClueWpsPrivate *priv;

        g_return_if_fail (GCLUE_IS_WPS (self));
        priv = gclue_wps_get_instance_private (self);

        if (!tower ||
            !(tower->tec > GCLUE_TOWER_TEC_UNKNOWN
              && tower->tec <= GCLUE_TOWER_TEC_MAX_VALID)) {
                priv->tower_valid = FALSE;
                return;
        }

        if (priv->tower_valid &&
            priv->tower_submitted) {
                priv->tower_submitted =
                        gclue_wps_tower_identical (&priv->tower,
                                                   tower);
        } else
                priv->tower_submitted = FALSE;

        priv->tower = *tower;
        priv->tower_valid = TRUE;
}

gboolean
gclue_wps_has_tower (GClueWps *self)
{
        GClueWpsPrivate *priv;

        g_return_val_if_fail (GCLUE_IS_WPS (self), FALSE);
        priv = gclue_wps_get_instance_private (self);

        return priv->tower_valid;
}

GClue3GTower *
gclue_wps_get_tower (GClueWps *self)
{
        GClueWpsPrivate *priv;

        g_return_val_if_fail (GCLUE_IS_WPS (self), NULL);
        priv = gclue_wps_get_instance_private (self);

        if (!priv->tower_valid)
                return NULL;

        return &priv->tower;
}

void
gclue_wps_set_tower_submitted (GClueWps *self, gboolean val)
{
        GClueWpsPrivate *priv;

        priv = gclue_wps_get_instance_private (self);
        g_return_if_fail (GCLUE_IS_WPS (self));

        priv->tower_submitted = val;
}

gboolean
gclue_wps_get_tower_submitted (GClueWps *self)
{
        GClueWpsPrivate *priv;

        priv = gclue_wps_get_instance_private (self);
        g_return_val_if_fail (GCLUE_IS_WPS (self), FALSE);

        return priv->tower_submitted;
}

gboolean
gclue_wps_operator_code_to_mcc_mnc (GClueWps *self,
                                    gint64      *mcc_p,
                                    gint64      *mnc_p)
{
        const gchar *opc;
        gchar *end;
        gchar mcc_str[GCLUE_3G_TOWER_COUNTRY_CODE_STR_LEN + 1] = { 0 };
        GClueWpsPrivate *priv;

        g_return_val_if_fail (GCLUE_IS_WPS (self), FALSE);
        priv = gclue_wps_get_instance_private (self);

        if (!priv->tower_valid)
                return FALSE;

        opc = priv->tower.opc;

        g_strlcpy (mcc_str, opc, GCLUE_3G_TOWER_COUNTRY_CODE_STR_LEN + 1);
        *mcc_p = g_ascii_strtoll (mcc_str, &end, 10);
        if (*end != '\0')
                goto error;

        *mnc_p = g_ascii_strtoll (opc + GCLUE_3G_TOWER_COUNTRY_CODE_STR_LEN,
                                  &end, 10);
        if (*end != '\0')
                goto error;

        return TRUE;
error:
        g_warning ("Operator code conversion failed");
        return FALSE;
}

gboolean
gclue_wps_towertec_to_radiotype (GClueWps *self,
                                 const char **radiotype_p)
{
        GClueWpsPrivate *priv;
        GClueTowerTec tec;

        *radiotype_p = NULL;
        g_return_val_if_fail (GCLUE_IS_WPS (self), FALSE);
        priv = gclue_wps_get_instance_private (self);

        if (!priv->tower_valid)
                return FALSE;


        tec = priv->tower.tec;
        if (tec <= 0 || tec > GCLUE_TOWER_TEC_MAX_VALID)
                return FALSE;

        *radiotype_p = radiotypes[tec];
        return TRUE;
}

gboolean
gclue_wps_supports_submit (GClueWps *self)
{
        GClueWpsPrivate *priv;

        g_return_val_if_fail (GCLUE_IS_WPS (self), FALSE);
        priv = gclue_wps_get_instance_private (self);
        return !!(priv->cb.create_submit_query);
}

gboolean
gclue_wps_parse_server_error (JsonObject *object, GError **error)
{
        JsonObject *error_obj;
        const char *message;

        if (!json_object_has_member (object, "error"))
            return FALSE;

        error_obj = json_object_get_object_member (object, "error");
        if (json_object_has_member (error_obj, "message")) {
                message = json_object_get_string_member (error_obj, "message");
        } else {
                message = "Unknown error";
        }

        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_FAILED, message);

        return TRUE;
}

GClueWps *
gclue_wps_get_singleton (const char *method)
{
        GClueWpsProvider providers[] = {
                {       "ichnaea",      gclue_wps_ichnaea_get_singleton         },
                {       "yandex",       gclue_wps_yandex_get_singleton          },
        };

        for (int i=0; i < G_N_ELEMENTS(providers); i++) {
                if ((g_strcmp0 (method, providers[i].name) == 0))
                return (*providers[i].get_wps)();
        }

        g_error ("Unknown WiFi method '%s'", method);
        return NULL;
}
