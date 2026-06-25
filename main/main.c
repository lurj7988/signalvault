#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "rf_control.h"
#include "wifi_station.h"
#include "mqtt_app.h"
#include "syn480r_debug.h"
#include "f115_debug.h"

static const char *TAG = "main";

static rf_control_t s_rf;
static mqtt_app_t s_mqtt;
#if CONFIG_SYN480R_DEBUG_LEVEL_INT > 0
static syn480r_debug_t s_syn480r_dbg;
static void learn_notify(void *ctx, bool learning)
{
    syn480r_debug_t *dbg = (syn480r_debug_t *)ctx;
    if (learning) {
        syn480r_debug_stop(dbg);
    } else {
        syn480r_debug_start(dbg, 0);
    }
}
#endif

void app_main(void)
{
    ESP_LOGI(TAG, "=== SignalVault 433MHz RF Manager ===");

    // NVS init (required for WiFi)
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // RF init
    ESP_ERROR_CHECK(rf_control_init(&s_rf, CONFIG_RF_TX_GPIO, CONFIG_RF_RX_GPIO));

    // ========== F115 发射调试（启动时运行一次） ==========
#ifdef CONFIG_F115_DEBUG_TEST
    f115_test_all(&s_rf, CONFIG_RF_TX_GPIO);
#endif

    // SYN480R debug
#if CONFIG_SYN480R_DEBUG_LEVEL_INT > 0
    syn480r_debug_level_t dbg_level = (syn480r_debug_level_t)CONFIG_SYN480R_DEBUG_LEVEL_INT;
    ESP_ERROR_CHECK(syn480r_debug_init(&s_syn480r_dbg, dbg_level, CONFIG_RF_RX_GPIO, &s_rf));

#ifdef CONFIG_SYN480R_DEBUG_NOISE_FLOOR
    ESP_LOGI(TAG, "=== SYN480R Startup Noise Floor Test ===");
    syn480r_measure_noise_floor(CONFIG_RF_RX_GPIO, 2000);
#endif

    ESP_ERROR_CHECK(syn480r_debug_start(&s_syn480r_dbg, 0));

    s_rf.learn_notify = learn_notify;
    s_rf.learn_notify_ctx = &s_syn480r_dbg;
#endif

    // WiFi
    ESP_ERROR_CHECK(wifi_station_init(CONFIG_WIFI_SSID, CONFIG_WIFI_PASSWORD));

    // MQTT
    ESP_ERROR_CHECK(mqtt_app_init(&s_mqtt, &s_rf));
    ESP_ERROR_CHECK(mqtt_app_start(&s_mqtt));

    ESP_LOGI(TAG, "Gate control ready (MQTT: %s)", CONFIG_MQTT_BROKER_URL);

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
