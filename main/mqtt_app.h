#pragma once

#include "rf_control.h"
#include "mqtt_client.h"

typedef struct {
    rf_control_t *rf;
    esp_mqtt_client_handle_t client;
    char *control_topic;
    char *status_topic;
} mqtt_app_t;

esp_err_t mqtt_app_init(mqtt_app_t *app, rf_control_t *rf);
esp_err_t mqtt_app_start(mqtt_app_t *app);
esp_err_t mqtt_app_publish_status(mqtt_app_t *app, const char *status);
