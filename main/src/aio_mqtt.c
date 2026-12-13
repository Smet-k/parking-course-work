#include "aio_mqtt.h"

#include <string.h>
#include <stdio.h>
#include "mqtt_client.h"
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "aio_mqtt";

static esp_mqtt_client_handle_t s_client = NULL;
static aio_command_cb_t s_command_cb = NULL;
static volatile bool s_connected = false;

/* One-shot reconnect flags, one per caller slot (see aio_mqtt_take_reconnect_flag).
   Set together on every MQTT_EVENT_CONNECTED, including the very first
   connect - a forced resync publish on first boot is harmless (it's just the
   first sample a task would have sent anyway), and treating first-connect the
   same as a reconnect avoids a separate "is this the first time" special case. */
static volatile bool s_reconnect_flag[2] = { false, false };

static void build_topic(char *out, size_t out_size, const char *feed_key)
{
    snprintf(out, out_size, "%s/feeds/%s", CONFIG_AIO_USERNAME, feed_key);
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                                int32_t event_id, void *event_data)
{
    (void)handler_args;
    (void)base;
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "connected to Adafruit IO");
        s_connected = true;
        s_reconnect_flag[0] = true;
        s_reconnect_flag[1] = true;
        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "disconnected from Adafruit IO");
        s_connected = false;
        break;

    case MQTT_EVENT_DATA: {
        char topic[128] = {0};
        int tlen = event->topic_len < (int)sizeof(topic) - 1 ? event->topic_len : (int)sizeof(topic) - 1;
        memcpy(topic, event->topic, tlen);

        const char *marker = "/feeds/";
        char *feed_key = strstr(topic, marker);
        if (feed_key && s_command_cb) {
            feed_key += strlen(marker);
            s_command_cb(feed_key, event->data, event->data_len);
        }
        break;
    }

    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "MQTT error event");
        break;

    default:
        break;
    }
}

esp_err_t aio_mqtt_start(aio_command_cb_t command_cb)
{
    s_command_cb = command_cb;

    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = "mqtt://io.adafruit.com:1883",
        .credentials.username = CONFIG_AIO_USERNAME,
        .credentials.client_id = CONFIG_AIO_USERNAME "-esp32",
        .credentials.authentication.password = CONFIG_AIO_KEY,
    };

    s_client = esp_mqtt_client_init(&mqtt_cfg);
    if (!s_client) {
        return ESP_FAIL;
    }

    ESP_ERROR_CHECK(esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL));
    return esp_mqtt_client_start(s_client);
}

bool aio_mqtt_is_connected(void)
{
    return s_connected;
}

bool aio_mqtt_take_reconnect_flag(int index)
{
    if (index < 0 || index >= 2) {
        return false;
    }
    bool was_set = s_reconnect_flag[index];
    s_reconnect_flag[index] = false;
    return was_set;
}

esp_err_t aio_publish(const char *feed_key, const char *payload)
{
    if (!s_client || !s_connected) {
        return ESP_ERR_INVALID_STATE;
    }
    char topic[128];
    build_topic(topic, sizeof(topic), feed_key);
    int msg_id = esp_mqtt_client_publish(s_client, topic, payload, 0, 1, 0);
    return msg_id >= 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t aio_subscribe(const char *feed_key)
{
    if (!s_client) {
        return ESP_ERR_INVALID_STATE;
    }
    char topic[128];
    build_topic(topic, sizeof(topic), feed_key);
    int msg_id = esp_mqtt_client_subscribe(s_client, topic, 1);
    return msg_id >= 0 ? ESP_OK : ESP_FAIL;
}
