#ifndef AIO_MQTT_H
#define AIO_MQTT_H

#include <stdbool.h>
#include "esp_err.h"

/**
 * Called whenever a message arrives on a feed this device has subscribed to.
 * feed_key is just the feed name (e.g. "park-1-cmd"), not the full topic.
 * payload is NOT null-terminated; use payload_len.
 */
typedef void (*aio_command_cb_t)(const char *feed_key, const char *payload, int payload_len);

/** Connects to Adafruit IO's MQTT broker using CONFIG_AIO_USERNAME / CONFIG_AIO_KEY. */
esp_err_t aio_mqtt_start(aio_command_cb_t command_cb);

/** true once the MQTT connection to Adafruit IO is up. */
bool aio_mqtt_is_connected(void);

/**
 * True exactly once per (re)connection since the last call for this index,
 * then false again until the next reconnect. index selects one of two
 * independent slots (one per parking spot's sonar_task), so both callers see
 * their own one-shot flag from the same underlying connect event. Meant to
 * drive a "resync current state/telemetry" publish after an outage, since a
 * dropped publish during a disconnect is otherwise never retried.
 */
bool aio_mqtt_take_reconnect_flag(int index);

/** Publishes payload (a JSON string) to <username>/feeds/<feed_key>. */
esp_err_t aio_publish(const char *feed_key, const char *payload);

/** Subscribes to <username>/feeds/<feed_key>; messages arrive via the command_cb given to aio_mqtt_start. */
esp_err_t aio_subscribe(const char *feed_key);

#endif // AIO_MQTT_H
