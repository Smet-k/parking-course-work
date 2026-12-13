#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <ctype.h>
#include <inttypes.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "cJSON.h"
#include "hc-sr04.h"
#include "wifi.h"
#include "aio_mqtt.h"
#include "occupancy_rule.h"

#define GPIO_SONAR_1_TRIGGER GPIO_NUM_16
#define GPIO_SONAR_1_ECHO GPIO_NUM_17
#define GPIO_SONAR_2_TRIGGER GPIO_NUM_18
#define GPIO_SONAR_2_ECHO GPIO_NUM_19

#define ECHO_TIMEOUT_US 30000
#define PING_SETTLE_MS 60      /* minimum quiet gap between any two sensors' pings */
#define SAMPLE_INTERVAL_MS 6000
#define PUBLISH_TOLERANCE_CM 1.0f

static const char *TAG = "app";


static SemaphoreHandle_t s_ping_mutex;
static int64_t s_last_ping_end_us = 0;

static volatile bool s_park_enabled[2] = { true, true };

static int park_index_from_prefix(const char *s)
{
    if (strncmp(s, "park-1", 6) == 0) return 0;
    if (strncmp(s, "park-2", 6) == 0) return 1;
    return -1;
}

static void sync_time(void)
{
    ESP_LOGI(TAG, "syncing time via SNTP");
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&config);
    if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000)) != ESP_OK) {
        ESP_LOGW(TAG, "SNTP sync timed out; timestamps will be wrong until it succeeds later");
    } else {
        ESP_LOGI(TAG, "time synced");
    }
}


static void iso8601_utc_now(char *out, size_t out_size)
{
    time_t now;
    time(&now);
    struct tm tm_utc;
    gmtime_r(&now, &tm_utc);
    strftime(out, out_size, "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
}

/* Returns false if the string isn't a well-formed ISO 8601 UTC timestamp. */
static bool parse_iso8601_utc(const char *s, time_t *out)
{
    struct tm tm_val = {0};
    if (!strptime(s, "%Y-%m-%dT%H:%M:%SZ", &tm_val)) {
        return false;
    }

    *out = mktime(&tm_val);
    return true;
}

static void publish_telemetry(const char *feed_key, const char *device_id, float distance_cm, const char *state_str)
{
    static uint32_t event_counter = 0;
    event_counter++;

    char event_id[48];
    snprintf(event_id, sizeof(event_id), "%s-%" PRIu32, device_id, event_counter);

    char observed_at[32];
    iso8601_utc_now(observed_at, sizeof(observed_at));

    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "schema_version", 1);
    cJSON_AddStringToObject(root, "event_id", event_id);
    cJSON_AddStringToObject(root, "device_id", device_id);
    cJSON_AddStringToObject(root, "observed_at", observed_at);
    cJSON_AddStringToObject(root, "metric", "distance");
    cJSON_AddNumberToObject(root, "value", distance_cm);
    cJSON_AddStringToObject(root, "unit", "cm");
    cJSON_AddStringToObject(root, "state", state_str);
    cJSON_AddStringToObject(root, "source", "sensor");

    char *json_str = cJSON_PrintUnformatted(root);
    if (json_str) {
        esp_err_t err = aio_publish(feed_key, json_str);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "publish to %s failed (%s)", feed_key, esp_err_to_name(err));
        }
        free(json_str);
    }
    cJSON_Delete(root);
}

static void publish_state(const char *device_id, occupancy_t state)
{
    char state_feed[48];
    snprintf(state_feed, sizeof(state_feed), "%s-state", device_id);
    esp_err_t err = aio_publish(state_feed, occupancy_to_string(state));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "publish to %s failed (%s)", state_feed, esp_err_to_name(err));
    }
}

#define SEEN_COMMAND_IDS_MAX 16
static char s_seen_command_ids[SEEN_COMMAND_IDS_MAX][48];
static int s_seen_command_ids_count = 0;
static int s_seen_command_ids_next = 0;

static bool command_id_seen_before(const char *command_id)
{
    for (int i = 0; i < s_seen_command_ids_count; i++) {
        if (strcmp(s_seen_command_ids[i], command_id) == 0) {
            return true;
        }
    }
    return false;
}

static void remember_command_id(const char *command_id)
{
    strncpy(s_seen_command_ids[s_seen_command_ids_next], command_id, sizeof(s_seen_command_ids[0]) - 1);
    s_seen_command_ids[s_seen_command_ids_next][sizeof(s_seen_command_ids[0]) - 1] = '\0';
    s_seen_command_ids_next = (s_seen_command_ids_next + 1) % SEEN_COMMAND_IDS_MAX;
    if (s_seen_command_ids_count < SEEN_COMMAND_IDS_MAX) {
        s_seen_command_ids_count++;
    }
}

static bool is_known_raw_value(const char *s)
{
    static const char *known[] = { "1", "0", "on", "off", "true", "false" };
    size_t len = strlen(s);
    if (len == 0 || len >= 8) {
        return false;
    }
    char lower[8];
    for (size_t i = 0; i < len; i++) {
        lower[i] = (char)tolower((unsigned char)s[i]);
    }
    lower[len] = '\0';
    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
        if (strcmp(lower, known[i]) == 0) {
            return true;
        }
    }
    return false;
}

static bool parse_toggle_value(const char *buf, bool *enabled_out)
{
    size_t len = strlen(buf);
    if (len == 0 || len >= 8) {
        return false;
    }
    char lower[8];
    for (size_t i = 0; i < len; i++) {
        lower[i] = (char)tolower((unsigned char)buf[i]);
    }
    lower[len] = '\0';

    if (strcmp(lower, "1") == 0 || strcmp(lower, "on") == 0 || strcmp(lower, "true") == 0) {
        *enabled_out = true;
        return true;
    }
    if (strcmp(lower, "0") == 0 || strcmp(lower, "off") == 0 || strcmp(lower, "false") == 0) {
        *enabled_out = false;
        return true;
    }
    return false;
}

static void build_ack_feed(const char *cmd_feed, char *out, size_t out_size)
{
    size_t len = strlen(cmd_feed);
    const char *suffix = "-cmd";
    size_t suffix_len = strlen(suffix);

    if (len > suffix_len && strcmp(cmd_feed + len - suffix_len, suffix) == 0) {
        size_t base_len = len - suffix_len;
        if (base_len >= out_size) base_len = out_size - 1;
        memcpy(out, cmd_feed, base_len);
        out[base_len] = '\0';
        strncat(out, "-ack", out_size - strlen(out) - 1);
    } else {
        snprintf(out, out_size, "%s-ack", cmd_feed);
    }
}

static void handle_command(const char *feed_key, const char *payload, int payload_len)
{
    char buf[128];
    int len = payload_len < (int)sizeof(buf) - 1 ? payload_len : (int)sizeof(buf) - 1;
    memcpy(buf, payload, len);
    buf[len] = '\0';

    ESP_LOGI(TAG, "command on %s: %s", feed_key, buf);

    cJSON *root = cJSON_Parse(buf);
    const char *command_id_str = NULL;
    bool had_explicit_id = false;
    bool expired = false;
    bool rejected = false;
    const char *reject_reason = NULL;

    if (!root && !is_known_raw_value(buf)) {
        rejected = true;
        reject_reason = "payload is neither valid JSON nor a recognized raw value (1/0/on/off/true/false)";
        ESP_LOGW(TAG, "command on %s rejected: %s", feed_key, reject_reason);
    }

    if (root) {
        cJSON *command_id = cJSON_GetObjectItem(root, "command_id");
        if (cJSON_IsString(command_id)) {
            command_id_str = command_id->valuestring;
            had_explicit_id = true;
        }

        cJSON *expires_at = cJSON_GetObjectItem(root, "expires_at");
        if (cJSON_IsString(expires_at)) {
            time_t expiry_epoch;
            if (parse_iso8601_utc(expires_at->valuestring, &expiry_epoch)) {
                time_t now;
                time(&now);
                if (now > expiry_epoch) {
                    expired = true;
                }
            } else {
                ESP_LOGW(TAG, "command on %s has an unparseable expires_at, ignoring deadline", feed_key);
            }
        }
    }

    char generated_id[48];
    if (!command_id_str) {
        static uint32_t raw_command_counter = 0;
        raw_command_counter++;
        snprintf(generated_id, sizeof(generated_id), "%s-raw-%" PRIu32, feed_key, raw_command_counter);
        command_id_str = generated_id;
    }

    if (expired) {
        ESP_LOGW(TAG, "command %s on %s arrived past its deadline, marking expired", command_id_str, feed_key);
    }

    bool is_duplicate = false;
    if (had_explicit_id) {
        is_duplicate = command_id_seen_before(command_id_str);
        if (is_duplicate) {
            ESP_LOGW(TAG, "command_id %s already processed, not re-applying (idempotent ack)", command_id_str);
        } else {
            remember_command_id(command_id_str);
        }
    }

    if (!rejected && !expired && !is_duplicate) {
        bool enable;
        if (parse_toggle_value(buf, &enable)) {
            int idx = park_index_from_prefix(feed_key);
            if (idx >= 0) {
                s_park_enabled[idx] = enable;
                ESP_LOGI(TAG, "%s: monitoring %s via command", feed_key, enable ? "enabled" : "disabled");
            }
        }
    }

    char ack_feed[48];
    build_ack_feed(feed_key, ack_feed, sizeof(ack_feed));

    char ack_at[32];
    iso8601_utc_now(ack_at, sizeof(ack_at));

    const char *status = rejected ? "rejected" : (expired ? "expired" : "applied");

    cJSON *ack = cJSON_CreateObject();
    cJSON_AddStringToObject(ack, "command_id", command_id_str);
    cJSON_AddStringToObject(ack, "status", status);
    if (rejected) {
        cJSON_AddStringToObject(ack, "reason", reject_reason);
    }
    cJSON_AddStringToObject(ack, "ack_at", ack_at);
    char *ack_str = cJSON_PrintUnformatted(ack);
    if (ack_str) {
        aio_publish(ack_feed, ack_str);
        free(ack_str);
    }
    cJSON_Delete(ack);

    if (root) {
        cJSON_Delete(root);
    }
}

static float ping_sensor_serialized(sonar_sensor_t *sensor)
{
    xSemaphoreTake(s_ping_mutex, portMAX_DELAY);

    if (s_last_ping_end_us != 0) {
        int64_t elapsed_ms = (esp_timer_get_time() - s_last_ping_end_us) / 1000;
        if (elapsed_ms < PING_SETTLE_MS) {
            vTaskDelay(pdMS_TO_TICKS(PING_SETTLE_MS - elapsed_ms));
        }
    }

    trigger_sonar_sensor(sensor);
    float distance = measure_distance(sensor);
    s_last_ping_end_us = esp_timer_get_time();

    xSemaphoreGive(s_ping_mutex);
    return distance;
}

typedef struct {
    sonar_sensor_t sensor;
    const char *telemetry_feed;
    const char *device_id;
    int park_index;
} sonar_task_args_t;


static void sonar_task(void *pvParameters)
{
    sonar_task_args_t *args = (sonar_task_args_t *)pvParameters;
    init_sonar_sensor(&args->sensor);

    occupancy_rule_state_t rule = occupancy_rule_init();
    float last_published = -1000.0f;

    while (1) {
        if (!s_park_enabled[args->park_index]) {

            vTaskDelay(pdMS_TO_TICKS(SAMPLE_INTERVAL_MS));
            continue;
        }

        float distance = ping_sensor_serialized(&args->sensor);

        if (distance < 0) {
            ESP_LOGW(TAG, "%s: echo timeout, discarding reading", args->device_id);
            vTaskDelay(pdMS_TO_TICKS(SAMPLE_INTERVAL_MS));
            continue;
        }

        bool force_resync = aio_mqtt_take_reconnect_flag(args->park_index);
        if (force_resync) {
            ESP_LOGI(TAG, "%s: MQTT (re)connected, resyncing current state/telemetry", args->device_id);
        }

        bool transitioned = occupancy_rule_advance(&rule, distance);
        const char *state_str = occupancy_to_string(rule.state);

        if (transitioned) {
            ESP_LOGI(TAG, "%s: transitioned to %s (%.2f cm)", args->device_id, state_str, distance);
        }

        if (transitioned || force_resync) {
            publish_state(args->device_id, rule.state);
        }

        if (fabsf(distance - last_published) > PUBLISH_TOLERANCE_CM || transitioned || force_resync) {
            last_published = distance;
            publish_telemetry(args->telemetry_feed, args->device_id, distance, state_str);
        }

        vTaskDelay(pdMS_TO_TICKS(SAMPLE_INTERVAL_MS));
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(wifi_init_sta());
    sync_time();
    ESP_ERROR_CHECK(aio_mqtt_start(handle_command));

    while (!aio_mqtt_is_connected()) {
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    aio_subscribe("park-1-cmd");
    aio_subscribe("park-2-cmd");

    s_ping_mutex = xSemaphoreCreateMutex();

    static sonar_task_args_t sonar1_args = {
        .sensor = {GPIO_SONAR_1_TRIGGER, GPIO_SONAR_1_ECHO, ECHO_TIMEOUT_US},
        .telemetry_feed = "park-1-telemetry",
        .device_id = "park-1",
        .park_index = 0,
    };
    static sonar_task_args_t sonar2_args = {
        .sensor = {GPIO_SONAR_2_TRIGGER, GPIO_SONAR_2_ECHO, ECHO_TIMEOUT_US},
        .telemetry_feed = "park-2-telemetry",
        .device_id = "park-2",
        .park_index = 1,
    };

    xTaskCreate(sonar_task, "sonar1_task", 4096, &sonar1_args, 5, NULL);
    xTaskCreate(sonar_task, "sonar2_task", 4096, &sonar2_args, 5, NULL);
}

