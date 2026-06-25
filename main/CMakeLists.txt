idf_component_register(
    SRCS "main.c"
         "wifi_station.c"
         "rf_control.c"
         "mqtt_app.c"
         "syn480r_debug.c"
         "f115_debug.c"
    INCLUDE_DIRS "."
    REQUIRES esp_wifi esp_netif esp_event nvs_flash driver esp_driver_rmt esp_driver_gpio
)
