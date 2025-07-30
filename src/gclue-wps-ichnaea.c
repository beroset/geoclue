/* vim: set et ts=8 sw=8: */
/*
 * Copyright 2014 Red Hat, Inc.
 *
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
 * Authors: Zeeshan Ali (Khattak) <zeeshanak@gnome.org>
 */

#include <glib.h>
#include <json-glib/json-glib.h>
#include "gclue-wps-ichnaea.h"
#include "gclue-config.h"
#include "gclue-wifi.h"

/**
 * SECTION:gclue-ichnaea
 * @short_description: Helpers to create queries for and parse response of,
 * Ichnaea-compatible service.
 *
 * Contains API to get the geolocation based on IP address, nearby WiFi networks
 * and 3GPP cell tower info. It uses
 * <ulink url="https://ichnaea.readthedocs.io/en/latest/api/geolocate.html">Ichnaea protocol</ulink>
 * to achieve that. The URL is kept in our configuration file so its easy
 * to switch to Google's API.
 **/

struct _GClueWpsIchnaea
{
        GObject parent_class;
};
G_DEFINE_TYPE (GClueWpsIchnaea, gclue_wps_ichnaea, GCLUE_TYPE_WPS)

SoupMessage *
gclue_wps_ichnaea_create_query (GClueWps  *self,
                            const char *url,
                            gboolean skip_tower,
                            gboolean skip_bss,
                            const char **query_data_description,
                            GError      **error)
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
        guint n_non_ignored_bsss;
        GList *iter;
        gint64 mcc, mnc;
        GClueWifi * wifi;
        g_autoptr(GBytes) body = NULL;

        builder = json_builder_new ();
        json_builder_begin_object (builder);

        wifi = gclue_wps_get_wifi (self);
        if (wifi && !skip_bss) {
                bss_list = gclue_wifi_get_bss_list (wifi);
        }
        /* We send pure geoip query using empty object if both bss_list and
         * tower are NULL.
         *
         * If the list of non-ignored BSSs is <2, don’t bother submitting the
         * BSS list as MLS will only do a geoip lookup anyway.
         * See https://ichnaea.readthedocs.io/en/latest/api/geolocate.html#field-definition
         */
        n_non_ignored_bsss = gclue_wps_get_non_ignored_bss_number (bss_list);

        if (!skip_tower &&
            gclue_wps_towertec_to_radiotype (self, &radiotype) &&
            gclue_wps_operator_code_to_mcc_mnc (self, &mcc, &mnc)) {
                GClue3GTower *tower = gclue_wps_get_tower (self);

                json_builder_set_member_name (builder, "radioType");
                json_builder_add_string_value (builder, radiotype);

                json_builder_set_member_name (builder, "cellTowers");
                json_builder_begin_array (builder);

                json_builder_begin_object (builder);

                json_builder_set_member_name (builder, "cellId");
                json_builder_add_int_value (builder, tower->cell_id);
                json_builder_set_member_name (builder, "mobileCountryCode");
                json_builder_add_int_value (builder, mcc);
                json_builder_set_member_name (builder, "mobileNetworkCode");
                json_builder_add_int_value (builder, mnc);
                json_builder_set_member_name (builder, "locationAreaCode");
                json_builder_add_int_value (builder, tower->lac);
                json_builder_set_member_name (builder, "radioType");
                json_builder_add_string_value (builder, radiotype);

                if (tower->signal_strength_valid) {
                        json_builder_set_member_name (builder, "signalStrength");
                        json_builder_add_int_value (builder, tower->signal_strength);
                }

                json_builder_end_object (builder);

                json_builder_end_array (builder);

                has_tower = TRUE;
        }

        if (n_non_ignored_bsss >= 2) {
                json_builder_set_member_name (builder, "wifiAccessPoints");
                json_builder_begin_array (builder);

                for (iter = bss_list; iter != NULL; iter = iter->next) {
                        WPABSS *bss = WPA_BSS (iter->data);
                        char mac[BSSID_STR_LEN + 1] = { 0 };
                        char ssid[MAX_SSID_LEN + 1] = { 0 };
                        gint16 strength_dbm;
                        guint age_ms;

                        if (gclue_wps_should_ignore_bss (bss))
                                continue;

                        json_builder_begin_object (builder);

                        json_builder_set_member_name (builder, "macAddress");
                        gclue_wps_get_bssid_from_bss (bss, mac);
                        json_builder_add_string_value (builder, mac);

                        json_builder_set_member_name (builder, "ssid");
                        gclue_wps_get_ssid_from_bss (bss, ssid);
                        json_builder_add_string_value (builder, ssid);

                        json_builder_set_member_name (builder, "signalStrength");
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
                } else {
                        *query_data_description = "GeoIP";
                }
        }

        return ret;
}

GClueLocation *
gclue_wps_ichnaea_parse_response (GClueWps   *self,
                                  const char *json,
                                  const char *location_description,
                                  GError    **error)
{
        g_autoptr(JsonParser) parser = NULL;
        JsonNode *node;
        JsonObject *object, *loc_object;
        g_autofree char *desc_new = NULL;
        GClueLocation *location;
        gdouble latitude, longitude, accuracy;

        parser = json_parser_new ();

        if (!json_parser_load_from_data (parser, json, -1, error))
                return NULL;

        node = json_parser_get_root (parser);
        object = json_node_get_object (node);

        if (gclue_wps_parse_server_error (object, error))
                return NULL;

        if (json_object_has_member (object, "fallback")) {
                const char *fallback;

                fallback = json_object_get_string_member (object, "fallback");
                if (fallback && strlen (fallback)) {
                        desc_new = g_strdup_printf ("%s fallback (from %s data)",
                                                    fallback, location_description);
                        location_description = desc_new;
                }
        }

        if (!json_object_has_member (object, "location")) {
                g_set_error_literal (error,
                                     G_IO_ERROR,
                                     G_IO_ERROR_FAILED,
                                     "No location object received");
                return NULL;
        }

        loc_object = json_object_get_object_member (object, "location");
        latitude = json_object_get_double_member (loc_object, "lat");
        longitude = json_object_get_double_member (loc_object, "lng");

        accuracy = json_object_get_double_member (object, "accuracy");

        location = gclue_location_new (latitude, longitude, accuracy,
                                       location_description);

        return location;
}

static SoupMessage *
gclue_wps_ichnaea_create_submit_query (GClueWps      *self,
                                       const char    *url,
                                       GClueLocation *location,
                                       GError       **error)
{
        SoupMessage *ret = NULL;
        SoupMessageHeaders *request_headers;
        JsonBuilder *builder;
        JsonGenerator *generator;
        JsonNode *root_node;
        char *data;
        g_autoptr(GList) bss_list = NULL;
        const char *nick, *radiotype;
        gsize data_len;
        GList *iter;
        gdouble lat, lon, accuracy, altitude, speed;
        guint64 time_ms;
        gint64 mcc, mnc;
        GClueConfig *config;
        GClueWifi * wifi;
        g_autoptr(GBytes) body = NULL;

        if (gclue_wps_get_bss_submitted (self) &&
            (!gclue_wps_has_tower (self) ||
             gclue_wps_get_tower_submitted (self)))
        {
                g_debug ("Already created submit req for this data (bss submitted %d; tower: valid %d submitted %d)",
                         (int)gclue_wps_get_bss_submitted (self),
                         (int)gclue_wps_has_tower (self),
                         (int)gclue_wps_get_tower_submitted (self));
                goto out;
        }

        g_assert (url != NULL);

        config = gclue_config_get_singleton ();
        nick = gclue_config_get_wifi_submit_nick (config);

        builder = json_builder_new ();
        json_builder_begin_object (builder);

        json_builder_set_member_name (builder, "items");
        json_builder_begin_array (builder);

        json_builder_begin_object (builder);

        json_builder_set_member_name (builder, "timestamp");
        time_ms = 1000 * gclue_location_get_timestamp (location);
        json_builder_add_int_value (builder, time_ms);

        json_builder_set_member_name (builder, "position");
        json_builder_begin_object (builder);

        lat = gclue_location_get_latitude (location);
        json_builder_set_member_name (builder, "latitude");
        json_builder_add_double_value (builder, lat);

        lon = gclue_location_get_longitude (location);
        json_builder_set_member_name (builder, "longitude");
        json_builder_add_double_value (builder, lon);

        accuracy = gclue_location_get_accuracy (location);
        if (accuracy != GCLUE_LOCATION_ACCURACY_UNKNOWN) {
                json_builder_set_member_name (builder, "accuracy");
                json_builder_add_double_value (builder, accuracy);
        }

        altitude = gclue_location_get_altitude (location);
        if (altitude != GCLUE_LOCATION_ALTITUDE_UNKNOWN) {
                json_builder_set_member_name (builder, "altitude");
                json_builder_add_double_value (builder, altitude);
        }

        speed = gclue_location_get_speed (location);
        if (speed != GCLUE_LOCATION_SPEED_UNKNOWN) {
                json_builder_set_member_name (builder, "speed");
                json_builder_add_double_value (builder, speed);
        }

        json_builder_end_object (builder); /* position */

        wifi = gclue_wps_get_wifi (self);
        if (wifi) {
                bss_list = gclue_wifi_get_bss_list (wifi);
        }
        if (bss_list != NULL) {
                json_builder_set_member_name (builder, "wifiAccessPoints");
                json_builder_begin_array (builder);

                for (iter = bss_list; iter != NULL; iter = iter->next) {
                        WPABSS *bss = WPA_BSS (iter->data);
                        char mac[BSSID_STR_LEN + 1] = { 0 };
                        char ssid[MAX_SSID_LEN + 1] = { 0 };
                        gint16 strength_dbm;
                        guint16 frequency;
                        guint age_ms;

                        if (gclue_wps_should_ignore_bss (bss))
                                continue;

                        json_builder_begin_object (builder);

                        json_builder_set_member_name (builder, "macAddress");
                        gclue_wps_get_bssid_from_bss (bss, mac);
                        json_builder_add_string_value (builder, mac);

                        json_builder_set_member_name (builder, "ssid");
                        gclue_wps_get_ssid_from_bss (bss, ssid);
                        json_builder_add_string_value (builder, ssid);

                        json_builder_set_member_name (builder, "signalStrength");
                        strength_dbm = wpa_bss_get_signal (bss);
                        json_builder_add_int_value (builder, strength_dbm);

                        json_builder_set_member_name (builder, "frequency");
                        frequency = wpa_bss_get_frequency (bss);
                        json_builder_add_int_value (builder, frequency);

                        json_builder_set_member_name (builder, "age");
                        age_ms = 1000 * wpa_bss_get_age (bss);
                        json_builder_add_int_value (builder, age_ms);

                        json_builder_end_object (builder);
                }

                json_builder_end_array (builder); /* wifiAccessPoints */
        }

        if (gclue_wps_towertec_to_radiotype (self, &radiotype) &&
            gclue_wps_operator_code_to_mcc_mnc (self, &mcc, &mnc)) {
                GClue3GTower *tower = gclue_wps_get_tower (self);

                json_builder_set_member_name (builder, "cellTowers");
                json_builder_begin_array (builder);

                json_builder_begin_object (builder);

                json_builder_set_member_name (builder, "radioType");
                json_builder_add_string_value (builder, radiotype);
                json_builder_set_member_name (builder, "cellId");
                json_builder_add_int_value (builder, tower->cell_id);
                json_builder_set_member_name (builder, "mobileCountryCode");
                json_builder_add_int_value (builder, mcc);
                json_builder_set_member_name (builder, "mobileNetworkCode");
                json_builder_add_int_value (builder, mnc);
                json_builder_set_member_name (builder, "locationAreaCode");
                json_builder_add_int_value (builder, tower->lac);

                if (tower->signal_strength_valid) {
                        json_builder_set_member_name (builder, "signalStrength");
                        json_builder_add_int_value (builder, tower->signal_strength);
                }

                json_builder_end_object (builder);

                json_builder_end_array (builder); /* cellTowers */
        }

        json_builder_end_object (builder);
        json_builder_end_array (builder); /* items */
        json_builder_end_object (builder);

        generator = json_generator_new ();
        root_node = json_builder_get_root (builder);
        json_generator_set_root (generator, root_node);
        data = json_generator_to_data (generator, &data_len);

        json_node_free (root_node);
        g_object_unref (builder);
        g_object_unref (generator);

        ret = soup_message_new ("POST", url);
        request_headers = soup_message_get_request_headers (ret);
        if (nick != NULL && nick[0] != '\0')
                soup_message_headers_append (request_headers,
                                             "X-Nickname",
                                             nick);
        body = g_bytes_new_take (data, data_len);
        soup_message_set_request_body_from_bytes (ret, "application/json", body);
        g_debug ("Sending following request to '%s':\n%s", url, data);

        gclue_wps_set_bss_submitted (self, TRUE);
        gclue_wps_set_tower_submitted (self, TRUE);
out:
        return ret;
}

static void
gclue_wps_ichnaea_finalize (GObject *object)
{
        G_OBJECT_CLASS (gclue_wps_ichnaea_parent_class)->finalize (object);
}

static void
gclue_wps_ichnaea_init (GClueWpsIchnaea *self)
{
        gclue_wps_set_callbacks (GCLUE_WPS (self),
                                 gclue_wps_ichnaea_create_query,
                                 gclue_wps_ichnaea_parse_response,
                                 gclue_wps_ichnaea_create_submit_query);
}

static void
gclue_wps_ichnaea_class_init (GClueWpsIchnaeaClass *klass)
{
        GObjectClass *object_class = G_OBJECT_CLASS (klass);

        object_class->finalize = gclue_wps_ichnaea_finalize;
}

GClueWps *
gclue_wps_ichnaea_get_singleton (void)
{
        static GClueWpsIchnaea *ichnaea = NULL;

        if (!ichnaea) {
                ichnaea = g_object_new (GCLUE_TYPE_WPS_ICHNAEA, NULL);
                g_object_add_weak_pointer (G_OBJECT (ichnaea), (gpointer) &ichnaea);
        } else
                g_object_ref (ichnaea);

        return GCLUE_WPS (ichnaea);
}
