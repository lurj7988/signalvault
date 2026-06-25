#pragma once

#include "esp_event.h"

esp_err_t wifi_station_init(const char *ssid, const char *password);
bool wifi_station_is_connected(void);
