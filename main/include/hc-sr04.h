#ifndef HC_SR04_H
#define HC_SR04_H
#include "driver/gpio.h"

typedef struct {
    gpio_num_t trigger_pin;
    gpio_num_t echo_pin;
    uint32_t echo_timeout_us;
} sonar_sensor_t;

void init_sonar_sensor(sonar_sensor_t *sensor);
void trigger_sonar_sensor(sonar_sensor_t* sensor);
float measure_distance(sonar_sensor_t* sensor);

#endif // HC_SR04_H
