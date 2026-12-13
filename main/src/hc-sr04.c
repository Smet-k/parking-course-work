#include "hc-sr04.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"

void init_sonar_sensor(sonar_sensor_t *sensor) {
    gpio_config_t trigger_conf = {
        .pin_bit_mask = (1ULL << sensor->trigger_pin),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&trigger_conf);

    gpio_config_t echo_conf = {
        .pin_bit_mask = (1ULL << sensor->echo_pin),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&echo_conf);
}

void trigger_sonar_sensor(sonar_sensor_t* sensor) {
    gpio_set_level(sensor->trigger_pin, 1);
    esp_rom_delay_us(10);
    gpio_set_level(sensor->trigger_pin, 0);
}

float measure_distance(sonar_sensor_t* sensor) {
    int64_t wait_start = esp_timer_get_time();
    while (gpio_get_level(sensor->echo_pin) == 0) {
        if (esp_timer_get_time() - wait_start > sensor->echo_timeout_us) return -1.0f;
    }
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(sensor->echo_pin) == 1) {
        if (esp_timer_get_time() - start > sensor->echo_timeout_us) return -1.0f;
    }
    int64_t end = esp_timer_get_time();

    return (end - start) / 58.0f;
}