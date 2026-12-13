#ifndef WIFI_H
#define WIFI_H

#include "esp_err.h"

/**
 * Connects to the WiFi network configured via `idf.py menuconfig`
 * (CONFIG_WIFI_SSID / CONFIG_WIFI_PASSWORD). Blocks until an IP address
 * is obtained or the connection attempt gives up after a few retries.
 */
esp_err_t wifi_init_sta(void);

#endif // WIFI_H
