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
 * Authors: Andrey Skvortsov <andrej.skvortzov@gmail.com>
 */

#include <glib.h>
#include <json-glib/json-glib.h>

#include "gclue-wps-yandex.h"
#include "gclue-wifi.h"

/**
 * SECTION:gclue-yandex
 * @short_description: Helpers to create queries for and parse response of,
 * Yandex Locator API
 *
 * Contains API to get the geolocation based on IP address, nearby WiFi networks
 * and 3GPP cell tower info. It uses
 * <ulink url="https://yandex.com/maps-api/docs/locator/index.html?lang=en">Yandex Locator
 * API</ulink> to achieve that. The URL is kept in our configuration file so
 * its easy to switch to other LBS services.
 **/

struct _GClueWpsYandex
{
        GObject parent_class;
};
G_DEFINE_TYPE (GClueWpsYandex, gclue_wps_yandex, GCLUE_TYPE_WPS)

static SoupMessage *
gclue_wps_yandex_create_query (GClueWps    *self,
                               const char  *url,
                               gboolean     skip_tower,
                               gboolean     skip_bss,
                               const char **query_data_description,
                               GError     **error)
{
        gboolean has_tower = FALSE, has_bss = FALSE;
        SoupMessage *ret = NULL;
        JsonBuilder *builder;
        g_autoptr(GList) bss_list = NULL;
        JsonGenerator *generator;
        JsonNode *root_node;
        char *data;
        gsize data_len;
        const char *radiotype;
        GList *iter;
        gint64 mcc, mnc;
        GClueWifi * wifi;
        g_autoptr(GBytes) body = NULL;

        g_return_val_if_fail (GCLUE_IS_WPS_YANDEX (self), NULL);
        builder = json_builder_new ();
        json_builder_begin_object (builder);

        wifi = gclue_wps_get_wifi (self);
        if (wifi && !skip_bss) {
                bss_list = gclue_wifi_get_bss_list (wifi);
        }

        if (!skip_tower &&
            gclue_wps_towertec_to_radiotype (self, &radiotype) &&
            gclue_wps_operator_code_to_mcc_mnc (self, &mcc, &mnc)) {
                GClue3GTower *tower = gclue_wps_get_tower (self);

                json_builder_set_member_name (builder, "cell");
                json_builder_begin_array (builder);

                json_builder_begin_object (builder);
                json_builder_set_member_name (builder, radiotype);
                json_builder_begin_object (builder);
                json_builder_set_member_name (builder,
                                              tower->tec == GCLUE_TOWER_TEC_4G ?
                                              "ci" : "cid");
                json_builder_add_int_value (builder, tower->cell_id);
                json_builder_set_member_name (builder, "mcc");
                json_builder_add_int_value (builder, mcc);
                json_builder_set_member_name (builder, "mnc");
                json_builder_add_int_value (builder, mnc);
                json_builder_set_member_name (builder,
                                              tower->tec == GCLUE_TOWER_TEC_4G ?
                                              "tac" : "lac");
                json_builder_add_int_value (builder, tower->lac);

                /* signal_strength is required field */
                json_builder_set_member_name (builder, "signal_strength");
                json_builder_add_int_value (builder,
                                            tower->signal_strength_valid ?
                                            tower->signal_strength : 0.0);

                json_builder_end_object (builder);
                json_builder_end_object (builder);
                json_builder_end_array (builder);

                has_tower = TRUE;
        }

        if (gclue_wps_get_non_ignored_bss_number (bss_list)) {
                json_builder_set_member_name (builder, "wifi");
                json_builder_begin_array (builder);

                for (iter = bss_list; iter != NULL; iter = iter->next) {
                        WPABSS *bss = WPA_BSS (iter->data);
                        char mac[BSSID_STR_LEN + 1] = { 0 };
                        gint16 strength_dbm;
                        guint age_ms;

                        if (gclue_wps_should_ignore_bss (bss))
                                continue;

                        json_builder_begin_object (builder);

                        json_builder_set_member_name (builder, "bssid");
                        gclue_wps_get_bssid_from_bss (bss, mac);
                        json_builder_add_string_value (builder, mac);

                        json_builder_set_member_name (builder, "signal_strength");
                        strength_dbm = wpa_bss_get_signal (bss);
                        json_builder_add_int_value (builder, strength_dbm);

                        json_builder_set_member_name (builder, "age");
                        age_ms = 1000 * wpa_bss_get_age (bss);
                        json_builder_add_int_value (builder, age_ms);

                        json_builder_end_object (builder);
                        has_bss = TRUE;
                }
                json_builder_end_array (builder);
        }
        json_builder_end_object (builder);

        generator = json_generator_new ();
        root_node = json_builder_get_root (builder);
        json_generator_set_root (generator, root_node);
        data = json_generator_to_data (generator, &data_len);

        json_node_free (root_node);
        g_object_unref (builder);
        g_object_unref (generator);

        ret = soup_message_new ("POST", url);
        body = g_bytes_new_take (data, data_len);
        soup_message_set_request_body_from_bytes (ret, "application/json", body);
        g_debug ("Sending following request to '%s':\n%s", url, data);

        if (query_data_description) {
                if (has_tower && has_bss) {
                        *query_data_description = "3GPP + WiFi";
                } else if (has_tower) {
                        *query_data_description = "3GPP";
                } else if (has_bss) {
                        *query_data_description = "WiFi";
                }
        }

        return ret;
}

static GClueLocation *
gclue_wps_yandex_parse_response (GClueWps   *self,
                                 const char *json,
                                 const char *location_description,
                                 GError    **error)
{
        g_autoptr(JsonParser) parser = NULL;
        JsonNode *node;
        JsonObject *object, *loc_object, *point_object;
        g_autofree char *desc_new = NULL;
        GClueLocation *location;
        gdouble latitude, longitude, accuracy;

        g_return_val_if_fail (GCLUE_IS_WPS_YANDEX (self), NULL);
        parser = json_parser_new ();

        if (!json_parser_load_from_data (parser, json, -1, error))
                return NULL;

        node = json_parser_get_root (parser);
        object = json_node_get_object (node);

        if (gclue_wps_parse_server_error (object, error))
                return NULL;

        if (!json_object_has_member (object, "location")) {
                g_set_error_literal (error,
                                     G_IO_ERROR,
                                     G_IO_ERROR_FAILED,
                                     "No location object received");
                return NULL;
        }

        loc_object = json_object_get_object_member (object, "location");
        point_object = json_object_get_object_member (loc_object, "point");
        latitude = json_object_get_double_member (point_object, "lat");
        longitude = json_object_get_double_member (point_object, "lon");

        accuracy = json_object_get_double_member (loc_object, "accuracy");

        location = gclue_location_new (latitude, longitude, accuracy,
                                       location_description);

        return location;
}

static void
gclue_wps_yandex_finalize (GObject *object)
{
        G_OBJECT_CLASS (gclue_wps_yandex_parent_class)->finalize (object);
}

static void
gclue_wps_yandex_init (GClueWpsYandex *self)
{
        gclue_wps_set_callbacks (GCLUE_WPS (self),
                                 gclue_wps_yandex_create_query,
                                 gclue_wps_yandex_parse_response,
                                 NULL);
}

static void
gclue_wps_yandex_class_init (GClueWpsYandexClass *klass)
{
        GObjectClass *object_class = G_OBJECT_CLASS (klass);

        object_class->finalize = gclue_wps_yandex_finalize;
}

GClueWps*
gclue_wps_yandex_get_singleton (void)
{
        static GClueWpsYandex *yandex = NULL;

        if (!yandex) {
                yandex = g_object_new (GCLUE_TYPE_WPS_YANDEX, NULL);
                g_object_add_weak_pointer (G_OBJECT (yandex), (gpointer) &yandex);
        } else
                g_object_ref (yandex);

        return GCLUE_WPS (yandex);
}
