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

#ifndef GCLUE_WPS_MOZILLA_H
#define GCLUE_WPS_MOZILLA_H

#include <glib.h>
#include "gclue-wps.h"

G_BEGIN_DECLS

#define GCLUE_TYPE_WPS_MOZILLA             (gclue_wps_mozilla_get_type())

G_DECLARE_FINAL_TYPE (GClueWpsMozilla, gclue_wps_mozilla, GCLUE, WPS_MOZILLA, GClueWps)

GClueWps       *gclue_wps_mozilla_get_singleton (void);

SoupMessage    *gclue_wps_mozilla_create_query (GClueWps *self, const char *url,
                                                gboolean skip_tower, gboolean skip_bss,
                                                const char **query_data_description,
                                                GError **error);

GClueLocation  *gclue_wps_mozilla_parse_response (GClueWps *self, const char *json,
                                                  const char *location_description,
                                                  GError **error);

G_END_DECLS

#endif /* GCLUE_WPS_MOZILLA_H */
