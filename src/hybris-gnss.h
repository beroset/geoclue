#ifndef HYBRIS_GNSS_H
#define HYBRIS_GNSS_H

#include <glib.h>

typedef struct {
    double latitude;
    double longitude;
    double altitude;
    double accuracy;
    double speed;
    double heading;
    gint64 timestamp_ms;
} HybrisLocation;

typedef void (*HybrisLocationFunc)(const HybrisLocation *location,
                                   gpointer user_data);

gboolean hybris_gnss_start(HybrisLocationFunc cb, gpointer user_data);
void     hybris_gnss_stop(void);
#endif /* HYBRIS_GNSS_H */
