/* vim: set et ts=8 sw=8: */
#include "hybris-gnss.h"
#include <android-version.h>
#include <hardware/gps.h>

static const GpsInterface *gps = NULL;

static HybrisLocationFunc location_callback = NULL;
static gpointer callback_data = NULL;

static GMainContext *main_context = NULL;

static HybrisLocation pending_location;

static volatile gboolean running = FALSE;

static gboolean
deliver_location(gpointer data)
{
        HybrisLocation *loc = data;

        if (running && location_callback)
                location_callback(loc, callback_data);

        g_free(loc);
        return G_SOURCE_REMOVE;
}

static void
location_cb(GpsLocation *loc)
{
        HybrisLocation *copy = g_new(HybrisLocation, 1);

        copy->latitude = loc->latitude;
        pending_location.latitude = loc->latitude;
        pending_location.longitude = loc->longitude;
        pending_location.altitude = loc->altitude;
        pending_location.accuracy = loc->accuracy;
        pending_location.speed = loc->speed;
        pending_location.heading = loc->bearing;
        pending_location.timestamp_ms = loc->timestamp;

        g_main_context_invoke(main_context,
                      deliver_location,
                      copy);
}

static void
status_cb(GpsStatus *status)
{
        (void)status;
}

static GpsCallbacks callbacks = {
        .size = sizeof(GpsCallbacks),
        .location_cb = location_cb,
        .status_cb = status_cb,
};

static gboolean
hybris_gnss_init(void)
{
        int error;
        hw_module_t *module = NULL;
        struct gps_device_t *device;

        main_context = g_main_context_ref_thread_default();

        error = hw_get_module(GPS_HARDWARE_MODULE_ID,
                          (hw_module_t const **)&module);
        if (error)
                return FALSE;

        if (!module->methods->open(module, GPS_HARDWARE_MODULE_ID,
                                      (hw_device_t **)&device))
                gps = device->get_gps_interface(device);

        if (!gps)
                return FALSE;

        if (gps->init(&callbacks) != 0)
                return FALSE;

        return TRUE;
}

gboolean
hybris_gnss_start(HybrisLocationFunc callback,
                                  gpointer user_data)
{
        gboolean retval = TRUE;
        location_callback = callback;
        callback_data = user_data;
        if (hybris_gnss_init())
                gps->start();
        else
                retval = FALSE;
        running = retval;
        return retval;
}

void
hybris_gnss_stop(void)
{
        running = FALSE;
        location_callback = NULL;
        callback_data = NULL;
        if (gps)
                gps->stop();
}
