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
 * Authors: Ed Beroset <beroset@ieee.org>
 */

#include <glib.h>

#include "gclue-enum-types.h"
#include "gclue-hybris-source.h"
#include "gclue-location.h"
#include "hybris-gnss.h"

struct _GClueHybrisSourcePrivate {
        short unused; // don't need this, but keep compiler happy
};

G_DEFINE_TYPE_WITH_CODE (GClueHybrisSource,
                         gclue_hybris_source,
                         GCLUE_TYPE_LOCATION_SOURCE,
                         G_ADD_PRIVATE (GClueHybrisSource))

static GClueLocationSourceStartResult
gclue_hybris_source_start (GClueLocationSource *source);

static GClueLocationSourceStopResult
gclue_hybris_source_stop (GClueLocationSource *source);

static void
on_location (const HybrisLocation *loc,
             gpointer              user_data)
{
        g_autoptr(GClueLocation) location = NULL;

        location = gclue_location_new_full (
                        loc->latitude,
                        loc->longitude,
                        loc->accuracy,
                        loc->speed,
                        loc->heading,
                        loc->altitude,
                        loc->timestamp_ms,
                        "hybris");

        gclue_location_source_set_location (
                        GCLUE_LOCATION_SOURCE (user_data),
                        location);
        g_debug("Hybris fix %.6f %.6f accuracy %.1f",
                loc->latitude,
                loc->longitude,
                loc->accuracy);
}

static void
gclue_hybris_source_finalize (GObject *object)
{
        /* The backend should already have been stopped by stop().
         * Nothing Hybris-specific needs to be cleaned up here.
         */

        G_OBJECT_CLASS (gclue_hybris_source_parent_class)->finalize (object);
}

static void
gclue_hybris_source_class_init (GClueHybrisSourceClass *klass)
{
        g_warning("HYBRIS CLASS INIT");
        GObjectClass *object_class;
        GClueLocationSourceClass *source_class;

        object_class = G_OBJECT_CLASS (klass);
        source_class = GCLUE_LOCATION_SOURCE_CLASS (klass);

        object_class->finalize = gclue_hybris_source_finalize;

        source_class->start = gclue_hybris_source_start;
        source_class->stop  = gclue_hybris_source_stop;
}

static void
gclue_hybris_source_init (GClueHybrisSource *source)
{
        g_warning("HYBRIS INSTANCE INIT");
        g_object_set (G_OBJECT (source),
                      "available-accuracy-level",
                      GCLUE_ACCURACY_LEVEL_EXACT,
                      NULL);
}

/*****************************************************************************/

/**
 * gclue_hybris_source_get_singleton:
 *
 * Get the #GClueHybrisSource singleton.
 *
 * Returns: (transfer full): a new ref to #GClueHybrisSource.
 * Use g_object_unref() when done.
 */
GClueHybrisSource *
gclue_hybris_source_get_singleton (void)
{
        static GClueHybrisSource *source = NULL;
        g_warning("HYBRIS SINGLETON CREATED");

        if (source == NULL) {
                source = g_object_new (GCLUE_TYPE_HYBRIS_SOURCE,
                                       "priority-source", TRUE,
                                       "compute-movement", TRUE,
                                       NULL);

                g_object_add_weak_pointer (G_OBJECT (source),
                                           (gpointer *) &source);
        } else {
                g_object_ref (source);
        }

        return source;
}

static GClueLocationSourceStartResult
gclue_hybris_source_start (GClueLocationSource *location_source)
{
        GClueLocationSourceClass *base_class;
        GClueLocationSourceStartResult result;
        g_debug("Starting Hybris GNSS backend");

        base_class =
                GCLUE_LOCATION_SOURCE_CLASS (gclue_hybris_source_parent_class);

        result = base_class->start (location_source);
        if (result == GCLUE_LOCATION_SOURCE_START_RESULT_FAILED)
                return result;
        if (!hybris_gnss_start (on_location, location_source))
                return GCLUE_LOCATION_SOURCE_START_RESULT_FAILED;

        return result;
}

static GClueLocationSourceStopResult
gclue_hybris_source_stop (GClueLocationSource *location_source)
{
        GClueLocationSourceClass *base_class;
        GClueLocationSourceStopResult result;
        g_debug("Stopping Hybris GNSS backend");

        base_class =
                GCLUE_LOCATION_SOURCE_CLASS (gclue_hybris_source_parent_class);

        result = base_class->stop (location_source);

        if (result == GCLUE_LOCATION_SOURCE_STOP_RESULT_STILL_USED)
                return result;

        hybris_gnss_stop ();

        return result;
}
