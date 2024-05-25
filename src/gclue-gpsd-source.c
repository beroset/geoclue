/* vim: set et ts=8 sw=8: */
/*
 * Copyright 2025 Bardia Moshiri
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
 * Authors: Bardia Moshiri <bardia@furilabs.com>
 */

#include <stdlib.h>
#include <stdio.h>
#include <gps.h>
#include "gclue-gpsd-source.h"
#include "gclue-location.h"
#include "config.h"
#include "gclue-enum-types.h"

struct _GClueGpsdSourcePrivate {
        GCancellable         *cancellable;

        GDBusConnection      *system_bus;
        guint                 subscription_id;

        GThread              *gpsd_thread;
        GMainContext         *gpsd_context;
        GMainLoop            *gpsd_loop;
        gboolean              gpsd_thread_running;

        struct gps_data_t     gps_data;
        gboolean              connected;
};

G_DEFINE_TYPE_WITH_CODE (GClueGpsdSource,
                         gclue_gpsd_source,
                         GCLUE_TYPE_LOCATION_SOURCE,
                         G_ADD_PRIVATE (GClueGpsdSource))

static GClueLocationSourceStartResult
gclue_gpsd_source_start (GClueLocationSource *source);
static GClueLocationSourceStopResult
gclue_gpsd_source_stop (GClueLocationSource *source);

static void
connect_to_service (GClueGpsdSource *source);
static void
disconnect_from_service (GClueGpsdSource *source);

#define GPSD_SERVER        "localhost"
#define GPSD_PORT          "2947"

static gboolean
gpsd_read_data (gpointer user_data)
{
        GClueGpsdSource *source = GCLUE_GPSD_SOURCE (user_data);
        GClueGpsdSourcePrivate *priv = source->priv;

        if (!priv->connected) {
                int ret;
                g_debug ("Opening GPSD connection...");
                if ((ret = gps_open (GPSD_SERVER, GPSD_PORT, &priv->gps_data)) == -1) {
                        g_debug ("Failed to open GPSD connection: %d", ret);
                        return G_SOURCE_CONTINUE;
                }

                gps_stream (&priv->gps_data, WATCH_ENABLE | WATCH_JSON, NULL);
                priv->connected = TRUE;
                g_debug ("GPSD connection established and stream enabled");
        }

        if (gps_waiting (&priv->gps_data, 0)) {
                if (gps_read (&priv->gps_data, NULL, 0) == -1) {
                        g_debug ("GPSD connection lost, will retry...");
                        gps_stream (&priv->gps_data, WATCH_DISABLE, NULL);
                        gps_close (&priv->gps_data);
                        priv->connected = FALSE;
                }
        }

        return G_SOURCE_CONTINUE;
}

static gpointer
gpsd_thread_func (gpointer data)
{
        GClueGpsdSource *source = GCLUE_GPSD_SOURCE (data);
        GClueGpsdSourcePrivate *priv = source->priv;

        g_debug ("GPSD thread starting...");

        priv->connected = FALSE;

        priv->gpsd_context = g_main_context_new ();
        g_main_context_push_thread_default (priv->gpsd_context);

        priv->gpsd_loop = g_main_loop_new (priv->gpsd_context, FALSE);

        g_timeout_add_full (G_PRIORITY_DEFAULT,
                            100,
                            gpsd_read_data,
                            source,
                            NULL);

        g_debug ("Starting GPSD polling loop");
        g_main_loop_run (priv->gpsd_loop);

        if (priv->connected) {
                g_debug ("Cleaning up GPSD connection");
                gps_stream (&priv->gps_data, WATCH_DISABLE, NULL);
                gps_close (&priv->gps_data);
                priv->connected = FALSE;
        }

        g_main_context_pop_thread_default (priv->gpsd_context);
        g_main_context_unref (priv->gpsd_context);
        priv->gpsd_context = NULL;
        g_main_loop_unref (priv->gpsd_loop);
        priv->gpsd_loop = NULL;

        g_debug ("GPSD thread exiting");
        return NULL;
}

static void
set_location (GClueLocation *location,
             gpointer user_data)
{
        GClueGpsdSource *source = GCLUE_GPSD_SOURCE (user_data);
        gclue_location_source_set_location (GCLUE_LOCATION_SOURCE (source), location);
}

static void
on_bus_signal (GDBusConnection *connection,
               const gchar     *sender_name,
               const gchar     *object_path,
               const gchar     *interface_name,
               const gchar     *signal_name,
               GVariant       *parameters,
               gpointer        user_data)
{
        GClueGpsdSource *source = GCLUE_GPSD_SOURCE (user_data);
        gdouble time, time_uncertainty, latitude, longitude;
        gdouble horizontal_uncertainty, altitude, altitude_uncertainty;
        gdouble course, course_uncertainty, speed, speed_uncertainty;
        gdouble climb, climb_uncertainty;
        gint32 mode;
        const gchar *name;

        if (g_strcmp0 (signal_name, "fix") != 0)
                return;

        g_variant_get (parameters,
                       "(didddddddddddds)",
                       &time,
                       &mode,
                       &time_uncertainty,
                       &latitude,
                       &longitude,
                       &horizontal_uncertainty,
                       &altitude,
                       &altitude_uncertainty,
                       &course,
                       &course_uncertainty,
                       &speed,
                       &speed_uncertainty,
                       &climb,
                       &climb_uncertainty,
                       &name);

        GClueLocation *location;
        location = gclue_location_new_full (latitude,
                                            longitude,
                                            horizontal_uncertainty,
                                            speed,
                                            course,
                                            altitude,
                                            time,
                                            "GPSD location");

        g_debug ("GPSD: Location timestamp: %" G_GUINT64_FORMAT, (guint64) time);
        g_debug ("GPSD: Latitude: %f, Longitude: %f", latitude, longitude);
        g_debug ("GPSD: Altitude: %f meters", altitude);
        g_debug ("GPSD: Speed: %f knots", speed);
        g_debug ("GPSD: Bearing: %f degrees", course);
        g_debug ("GPSD: Horizontal Accuracy: %f meters", horizontal_uncertainty);
        g_debug ("GPSD: Vertical Accuracy: %f meters", altitude_uncertainty);
        g_debug ("GPSD: Mode: %d", mode);
        g_debug ("GPSD: Time Uncertainty: %f", time_uncertainty);
        g_debug ("GPSD: Course Uncertainty: %f", course_uncertainty);
        g_debug ("GPSD: Speed Uncertainty: %f", speed_uncertainty);
        g_debug ("GPSD: Climb: %f", climb);
        g_debug ("GPSD: Climb Uncertainty: %f", climb_uncertainty);
        g_debug ("GPSD: Source Name: %s", name);

        set_location (location, source);
        g_object_unref (location);
}

static void
on_bus_acquired (GObject      *source_object,
                 GAsyncResult *res,
                 gpointer      user_data)
{
        GClueGpsdSource *source = GCLUE_GPSD_SOURCE (user_data);
        GClueGpsdSourcePrivate *priv = source->priv;
        GError *error = NULL;

        priv->system_bus = g_dbus_connection_new_for_address_finish (res, &error);
        if (error != NULL) {
                g_warning ("Failed to connect to system bus: %s", error->message);
                g_error_free (error);
                return;
        }

        priv->subscription_id = g_dbus_connection_signal_subscribe (priv->system_bus,
                                                                    NULL,
                                                                    "org.gpsd",
                                                                    NULL,
                                                                    NULL,
                                                                    NULL,
                                                                    G_DBUS_SIGNAL_FLAGS_NONE,
                                                                    on_bus_signal,
                                                                    source,
                                                                    NULL);

        priv->gpsd_thread_running = TRUE;
        priv->gpsd_thread = g_thread_new ("gpsd-thread", gpsd_thread_func, source);
}

static void
connect_to_service (GClueGpsdSource *source)
{
        GClueGpsdSourcePrivate *priv = source->priv;

        g_cancellable_reset (priv->cancellable);

        g_dbus_connection_new_for_address (g_dbus_address_get_for_bus_sync (G_BUS_TYPE_SYSTEM, NULL, NULL),
                                           G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                           G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
                                           NULL,
                                           priv->cancellable,
                                           on_bus_acquired,
                                           source);
}

static void
disconnect_from_service (GClueGpsdSource *source)
{
        GClueGpsdSourcePrivate *priv = source->priv;

        g_cancellable_cancel (priv->cancellable);

        if (priv->system_bus != NULL) {
                if (priv->subscription_id > 0) {
                        g_dbus_connection_signal_unsubscribe (priv->system_bus,
                                                              priv->subscription_id);
                        priv->subscription_id = 0;
                }
                g_clear_object (&priv->system_bus);
        }

        if (priv->gpsd_loop != NULL) {
                g_debug ("Quitting GPSD main loop");
                g_main_context_invoke (priv->gpsd_context,
                                       (GSourceFunc) g_main_loop_quit,
                                       priv->gpsd_loop);
        }
}

static void
gclue_gpsd_source_finalize (GObject *ggpsd)
{
        GClueGpsdSourcePrivate *priv = GCLUE_GPSD_SOURCE (ggpsd)->priv;

        G_OBJECT_CLASS (gclue_gpsd_source_parent_class)->finalize (ggpsd);

        g_clear_object (&priv->cancellable);

        if (priv->system_bus != NULL) {
                if (priv->subscription_id > 0)
                        g_dbus_connection_signal_unsubscribe (priv->system_bus,
                                                              priv->subscription_id);
                g_clear_object (&priv->system_bus);
        }

        priv->gpsd_thread_running = FALSE;
        if (priv->gpsd_thread != NULL) {
                g_thread_join (priv->gpsd_thread);
                priv->gpsd_thread = NULL;
        }
}

static void
gclue_gpsd_source_class_init (GClueGpsdSourceClass *klass)
{
        GClueLocationSourceClass *source_class = GCLUE_LOCATION_SOURCE_CLASS (klass);
        GObjectClass *ggpsd_class = G_OBJECT_CLASS (klass);

        ggpsd_class->finalize = gclue_gpsd_source_finalize;

        source_class->start = gclue_gpsd_source_start;
        source_class->stop = gclue_gpsd_source_stop;
}

static void
gclue_gpsd_source_init (GClueGpsdSource *source)
{
        GClueGpsdSourcePrivate *priv;

        source->priv = gclue_gpsd_source_get_instance_private (source);
        priv = source->priv;

        priv->cancellable = g_cancellable_new ();

        GClueAccuracyLevel level;
        level = GCLUE_ACCURACY_LEVEL_EXACT;
        g_debug ("Setting accuracy level to %s: %u",
                 G_OBJECT_TYPE_NAME (source), level);
        g_object_set (G_OBJECT (source),
                      "available-accuracy-level", level, NULL);

        connect_to_service (source);
}

/**
 * gclue_gpsd_source_get_singleton:
 *
 * Get the #GClueGpsdSource singleton.
 *
 * Returns: (transfer full): a new ref to #GClueGpsdSource. Use g_object_unref()
 * when done.
 **/
GClueGpsdSource *
gclue_gpsd_source_get_singleton (void)
{
        static GClueGpsdSource *source = NULL;

        if (source == NULL) {
                source = g_object_new (GCLUE_TYPE_GPSD_SOURCE, NULL);
                g_object_add_weak_pointer (G_OBJECT (source),
                                         (gpointer) &source);
        } else
                g_object_ref (source);

        return source;
}

static GClueLocationSourceStartResult
gclue_gpsd_source_start (GClueLocationSource *source)
{
        GClueLocationSourceClass *base_class;
        GClueLocationSourceStartResult base_result;

        g_return_val_if_fail (GCLUE_IS_GPSD_SOURCE (source),
                              GCLUE_LOCATION_SOURCE_START_RESULT_FAILED);

        base_class = GCLUE_LOCATION_SOURCE_CLASS (gclue_gpsd_source_parent_class);
        base_result = base_class->start (source);
        if (base_result == GCLUE_LOCATION_SOURCE_START_RESULT_FAILED)
                return base_result;

        connect_to_service (GCLUE_GPSD_SOURCE (source));

        return TRUE;
}

static GClueLocationSourceStopResult
gclue_gpsd_source_stop (GClueLocationSource *source)
{
        GClueLocationSourceClass *base_class;
        GClueLocationSourceStopResult base_result;

        g_return_val_if_fail (GCLUE_IS_GPSD_SOURCE (source), FALSE);

        base_class = GCLUE_LOCATION_SOURCE_CLASS (gclue_gpsd_source_parent_class);
        base_result = base_class->stop (source);
        if (base_result == GCLUE_LOCATION_SOURCE_STOP_RESULT_STILL_USED)
                return base_result;

        disconnect_from_service (GCLUE_GPSD_SOURCE (source));

        return TRUE;
}
