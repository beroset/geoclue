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

#ifndef GCLUE_WPS_COMMON_H
#define GCLUE_WPS_COMMON_H

#include <glib.h>
#include <libsoup/soup.h>
#include <json-glib/json-glib.h>
#include <wpa_supplicant-interface.h>
#include "gclue-3g-tower.h"
#include "gclue-location.h"

G_BEGIN_DECLS

#define BSSID_LEN 6
#define BSSID_STR_LEN ((BSSID_LEN*3)-1)
#define MAX_SSID_LEN 32

#define GCLUE_TYPE_WPS            (gclue_wps_get_type ())

G_DECLARE_DERIVABLE_TYPE (GClueWps, gclue_wps, GCLUE, WPS, GObject)

struct _GClueWpsClass
{
        GObjectClass parent_class;
};

struct GClueWifi;
typedef struct _GClueWifi GClueWifi;

typedef SoupMessage *   (*gclue_wps_create_query_cb)        (GClueWps    *self,
                                                             const char  *url,
                                                             gboolean     skip_tower,
                                                             gboolean     skip_bss,
                                                             const char **query_data_description,
                                                             GError      **error);

typedef         GClueLocation *         (*gclue_wps_parse_response_cb)      (GClueWps    *self,
                                                             const char  *json,
                                                             const char  *location_description,
                                                             GError     **error);

typedef         SoupMessage *   (*gclue_wps_create_submit_query_cb) (GClueWps      *self,
                                                             const char    *url,
                                                             GClueLocation *location,
                                                             GError       **error);

void            gclue_wps_set_callbacks (GClueWps *self,
                                         gclue_wps_create_query_cb create_query,
                                         gclue_wps_parse_response_cb parse_response,
                                         gclue_wps_create_submit_query_cb create_submit_query);
gboolean        gclue_wps_supports_submit (GClueWps *self);

void            gclue_wps_set_wifi (GClueWps *self, GClueWifi *wifi);
GClueWifi      *gclue_wps_get_wifi (GClueWps *self);
gboolean        gclue_wps_test_set_wifi (GClueWps *self, GClueWifi *old, GClueWifi *new);
void            gclue_wps_set_bss_submitted (GClueWps *self, gboolean val);
gboolean        gclue_wps_get_bss_submitted (GClueWps *self);

void            gclue_wps_set_tower (GClueWps *self, const GClue3GTower *tower);
gboolean        gclue_wps_has_tower (GClueWps *self);
GClue3GTower   *gclue_wps_get_tower (GClueWps *self);
void            gclue_wps_set_tower_submitted (GClueWps *self, gboolean val);
gboolean        gclue_wps_get_tower_submitted (GClueWps *self);
gboolean        gclue_wps_operator_code_to_mcc_mnc (GClueWps *self, gint64 *mcc_p, gint64 *mnc_p);
gboolean        gclue_wps_towertec_to_radiotype (GClueWps *self, const char **radiotype_p);

SoupMessage    *gclue_wps_create_query (GClueWps *self,         const char *url, gboolean skip_tower,
                                        gboolean skip_bss, const char **query_data_description,
                                        GError **error);
GClueLocation  *gclue_wps_parse_response (GClueWps *self, const char *json,
                                          const char *location_description, GError **error);
SoupMessage    *gclue_wps_create_submit_query (GClueWps *self, const char *url,
                                               GClueLocation *location, GError **error);
gboolean        gclue_wps_parse_submit_response (GClueWps *self, const char *response_contents,
                                                 gint status_code, GError **error);

GClueWps       *gclue_wps_get_singleton (const char * method);

gboolean        gclue_wps_should_ignore_bss (WPABSS *bss);
gboolean        gclue_wps_get_bssid_from_bss (WPABSS *bss, char *bssid);
guint           gclue_wps_get_ssid_from_bss (WPABSS *bss, char *ssid);
guint           gclue_wps_get_non_ignored_bss_number (GList *bss_list);
gboolean        gclue_wps_parse_server_error (JsonObject *object, GError **error);

G_END_DECLS

#endif /* GCLUE_WPS_COMMON_H */
