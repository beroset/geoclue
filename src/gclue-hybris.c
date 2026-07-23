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

#include <stdlib.h>
#include <glib.h>
#include <string.h>
#include "gclue-hybris.h"
#include "gclue-location.h"

/**
 * SECTION:gclue-hybris
 * @short_description: WiFi-based geolocation
 * @include: gclue-glib/gclue-hybris.h
 *
 * Contains functions to get the geolocation from the hybris gps driver.
 **/

struct _GClueHYBRISPrivate {
        GCancellable *cancellable;

        gulong hybris_notify_id;
};

G_DEFINE_TYPE_WITH_CODE (GClueHYBRIS,
                         gclue_hybris,
                         GCLUE_TYPE_LOCATION_SOURCE,
                         G_ADD_PRIVATE (GClueHYBRIS))

static GClueLocationSourceStartResult
gclue_hybris_start (GClueLocationSource *source);
static GClueLocationSourceStopResult
gclue_hybris_stop (GClueLocationSource *source);

static void
refresh_accuracy_level (GClueHYBRIS *source)
{
        GClueAccuracyLevel new, existing;

        existing = gclue_location_source_get_available_accuracy_level
                        (GCLUE_LOCATION_SOURCE (source));

        new = GCLUE_ACCURACY_LEVEL_NONE;

        if (new != existing) {
                g_debug ("Available accuracy level from %s: %u",
                         G_OBJECT_TYPE_NAME (source), new);
                g_object_set (G_OBJECT (source),
                              "available-accuracy-level", new,
                              NULL);
        }
}

static void
on_hybris_enabled (GObject      *source_object,
                 GAsyncResult *result,
                 gpointer      user_data)
{
        g_warning ("Failed to enable hybris: unimplemented");
}

static void
on_is_hybris_available_notify (GObject    *gobject,
                             GParamSpec *pspec,
                             gpointer    user_data)
{
        GClueHYBRIS *source = GCLUE_HYBRIS (user_data);
        GClueHYBRISPrivate *priv = source->priv;

        refresh_accuracy_level (source);

        if (gclue_location_source_get_active (GCLUE_LOCATION_SOURCE (source)))
                g_warning ("Failed to notify: unimplemented");
}

static void
gclue_hybris_finalize (GObject *ghybris)
{
        GClueHYBRISPrivate *priv = GCLUE_HYBRIS (ghybris)->priv;

        G_OBJECT_CLASS (gclue_hybris_parent_class)->finalize (ghybris);

        //g_signal_handler_disconnect (priv->modem,
        //                             priv->hybris_notify_id);
        priv->hybris_notify_id = 0;

        g_cancellable_cancel (priv->cancellable);
        g_clear_object (&priv->cancellable);
}

static void
gclue_hybris_class_init (GClueHYBRISClass *klass)
{
        GClueLocationSourceClass *source_class = GCLUE_LOCATION_SOURCE_CLASS (klass);
        GObjectClass *ghybris_class = G_OBJECT_CLASS (klass);

        ghybris_class->finalize = gclue_hybris_finalize;

        source_class->start = gclue_hybris_start;
        source_class->stop = gclue_hybris_stop;
}

static void
gclue_hybris_init (GClueHYBRIS *source)
{
        GClueHYBRISPrivate *priv;

        source->priv = gclue_hybris_get_instance_private (source);
        priv = source->priv;

        priv->cancellable = g_cancellable_new ();
/*
        priv->modem = gclue_modem_manager_get_singleton ();
        priv->hybris_notify_id =
                        g_signal_connect (priv->modem,
                                          "notify::is-hybris-available",
                                          G_CALLBACK (on_is_hybris_available_notify),
                                          source);
                    */
}

static void
on_hybris_destroyed (gpointer data,
                 GObject *where_the_object_was)
{
        GClueHYBRIS **source = (GClueHYBRIS **) data;

        *source = NULL;
}

/**
 * gclue_hybris_get_singleton:
 *
 * Get the #GClueHYBRIS singleton.
 *
 * Returns: (transfer full): a new ref to #GClueHYBRIS. Use g_object_unref()
 * when done.
 **/
GClueHYBRIS *
gclue_hybris_get_singleton (void)
{
        static GClueHYBRIS *source = NULL;

        if (source == NULL) {
                source = g_object_new (GCLUE_TYPE_HYBRIS,
                                       "compute-movement", FALSE,
                                       NULL);
                g_object_weak_ref (G_OBJECT (source),
                                   on_hybris_destroyed,
                                   &source);
        } else
                g_object_ref (source);

        return source;
}

#if 0
static void
on_fix_hybris (GClueModem *modem,
             gdouble     latitude,
             gdouble     longitude,
             gpointer    user_data)
{
        GClueLocation *location;

        location = gclue_location_new (latitude,
                                       longitude,
                                       1000, /* Assume 1 km accuracy */
                                       "hybris");

        gclue_location_source_set_location (GCLUE_LOCATION_SOURCE (user_data),
                                            location);
        g_object_unref (location);
}
#endif

static GClueLocationSourceStartResult
gclue_hybris_start (GClueLocationSource *source)
{
        GClueLocationSourceClass *base_class;
        GClueHYBRISPrivate *priv;
        GClueLocationSourceStartResult base_result;

        g_return_val_if_fail (GCLUE_IS_LOCATION_SOURCE (source),
                              GCLUE_LOCATION_SOURCE_START_RESULT_FAILED);
        priv = GCLUE_HYBRIS (source)->priv;

        base_class = GCLUE_LOCATION_SOURCE_CLASS (gclue_hybris_parent_class);
        base_result = base_class->start (source);
        if (base_result != GCLUE_LOCATION_SOURCE_START_RESULT_OK)
                return base_result;
#if 0
        g_signal_connect (priv->modem,
                          "fix-hybris",
                          G_CALLBACK (on_fix_hybris),
                          source);
#endif

        return base_result;
}

static GClueLocationSourceStopResult
gclue_hybris_stop (GClueLocationSource *source)
{
        GClueHYBRISPrivate *priv = GCLUE_HYBRIS (source)->priv;
        GClueLocationSourceClass *base_class;
        g_autoptr(GError) error = NULL;
        GClueLocationSourceStopResult base_result;

        g_return_val_if_fail (GCLUE_IS_LOCATION_SOURCE (source), FALSE);

        base_class = GCLUE_LOCATION_SOURCE_CLASS (gclue_hybris_parent_class);
        base_result = base_class->stop (source);
        if (base_result == GCLUE_LOCATION_SOURCE_STOP_RESULT_STILL_USED)
                return base_result;
#if 0
        g_signal_handlers_disconnect_by_func (G_OBJECT (priv->modem),
                                              G_CALLBACK (on_fix_hybris),
                                              source);

        if (gclue_modem_get_is_hybris_available (priv->modem))
                if (!gclue_modem_disable_hybris (priv->modem,
                                               priv->cancellable,
                                               &error)) {
                        g_warning ("Failed to disable hybris: %s",
                                   error->message);
                }
#endif
        return base_result;
}
