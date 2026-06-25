/**
 * F115 433MHz 发射模块硬件调试工具
 *
 * 从底层到高层逐步验证：
 * - GPIO 翻转 → 万用表验证物理连线
 * - 载波发射 → 接收模块/收音机验证 433MHz 射频输出
 * - RMT PT2262 → 验证完整编码发射链路
 * - RMT 原始脉冲 → 验证 RMT 外设工作正常
 */

#include "f115_debug.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "f115_debug";

/* ========== 1. GPIO 翻转测试 ========== */

void f115_test_gpio_toggle(int tx_gpio, int count)
{
    ESP_LOGI(TAG, "=== GPIO Toggle Test (GPIO%d, %d times) ===", tx_gpio, count);
    ESP_LOGI(TAG, "Measure F115 DATA pin with multimeter, should see 0V/3.3V toggling.");

    gpio_config_t io_cfg = {
        .pin_bit_mask = 1ULL << tx_gpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_cfg);

    for (int i = 0; i < count; i++) {
        gpio_set_level(tx_gpio, 1);
        ESP_LOGI(TAG, "  [%d/%d] HIGH", i + 1, count);
        vTaskDelay(pdMS_TO_TICKS(1000));

        gpio_set_level(tx_gpio, 0);
        ESP_LOGI(TAG, "  [%d/%d] LOW", i + 1, count);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    gpio_set_level(tx_gpio, 0);

    ESP_LOGI(TAG, "--- Result ---");
    ESP_LOGI(TAG, "  Multimeter reads 0V/3.3V?  YES -> wiring OK");
    ESP_LOGI(TAG, "                             NO  -> check F115 DATA/ESP GPIO connection");
}

/* ========== 2. 载波发射测试 ========== */

void f115_test_carrier(int tx_gpio, uint32_t duration_ms)
{
    ESP_LOGI(TAG, "=== Carrier Test (GPIO%d, %lu ms) ===", tx_gpio, duration_ms);
    ESP_LOGI(TAG, "Put another 433MHz receiver or radio nearby.");
    ESP_LOGI(TAG, "You should hear noise change when carrier is ON.");

    gpio_config_t io_cfg = {
        .pin_bit_mask = 1ULL << tx_gpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_cfg);

    // OFF 3 秒
    gpio_set_level(tx_gpio, 0);
    ESP_LOGI(TAG, "Carrier OFF (3 sec baseline)...");
    vTaskDelay(pdMS_TO_TICKS(3000));

    // ON
    gpio_set_level(tx_gpio, 1);
    ESP_LOGI(TAG, "Carrier ON (%lu ms)...", duration_ms);
    vTaskDelay(pdMS_TO_TICKS(duration_ms));

    // OFF
    gpio_set_level(tx_gpio, 0);
    ESP_LOGI(TAG, "Carrier OFF.");

    ESP_LOGI(TAG, "--- Result ---");
    ESP_LOGI(TAG, "  Receiver noise changed?  YES -> F115 RF output OK");
    ESP_LOGI(TAG, "                          NO  -> F115 may be broken or not powered");
}

/* ========== 3. PT2262 编码发送测试 ========== */

void f115_test_send_pt2262(rf_control_t *rf, uint16_t code, int repeat)
{
    ESP_LOGI(TAG, "=== PT2262 Send Test (code=0x%04X, x%d) ===", code, repeat);
    ESP_LOGI(TAG, "Sending via RMT TX channel...");

    for (int i = 0; i < repeat; i++) {
        rf_pt2262_code_t scan = { .code = code };
        rmt_transmit_config_t tx_cfg = { .loop_count = 0 };
        esp_err_t ret = rmt_transmit(rf->tx_channel, rf->pt2262_encoder, &scan, sizeof(scan), &tx_cfg);
        if (ret == ESP_OK) {
            ESP_LOGI(TAG, "  [%d/%d] Sent OK", i + 1, repeat);
        } else {
            ESP_LOGE(TAG, "  [%d/%d] Send FAILED: 0x%x", i + 1, repeat, ret);
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    ESP_LOGI(TAG, "--- Result ---");
    ESP_LOGI(TAG, "  All sent OK?  YES -> RMT TX + F115 chain works");
    ESP_LOGI(TAG, "                NO  -> check RMT channel config");
}

/* ========== 4. 原始方波脉冲测试 ========== */

void f115_test_send_pulse(rf_control_t *rf, uint32_t pulse_us, int count)
{
    ESP_LOGI(TAG, "=== Raw Pulse Test (%u us x %d) ===", pulse_us, count);

    // 构造简单方波符号序列
    rmt_symbol_word_t symbols[128];
    int sym_count = count < 64 ? count : 64;
    for (int i = 0; i < sym_count; i++) {
        symbols[i] = (rmt_symbol_word_t){
            .level0 = 1, .duration0 = pulse_us,
            .level1 = 0, .duration1 = pulse_us,
        };
    }

    rmt_transmit_config_t tx_cfg = { .loop_count = 0 };
    esp_err_t ret = rmt_transmit(rf->tx_channel, rf->raw_encoder,
                                  symbols, sym_count * sizeof(rmt_symbol_word_t), &tx_cfg);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "  Sent %d pulses (%u us each) OK", sym_count, pulse_us);
    } else {
        ESP_LOGE(TAG, "  Send FAILED: 0x%x", ret);
    }

    ESP_LOGI(TAG, "--- Result ---");
    ESP_LOGI(TAG, "  Sent OK?  YES -> RMT TX channel works");
    ESP_LOGI(TAG, "            NO  -> check RMT init and GPIO config");
}

/* ========== 全部测试 ========== */

void f115_test_all(rf_control_t *rf, int tx_gpio)
{
    ESP_LOGI(TAG, "");
    ESP_LOGI(TAG, "################################");
    ESP_LOGI(TAG, "#   F115 Full Debug Sequence   #");
    ESP_LOGI(TAG, "################################");
    ESP_LOGI(TAG, "");

    // Test 1: GPIO toggle
    f115_test_gpio_toggle(tx_gpio, 3);
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Test 2: Carrier (2 sec)
    f115_test_carrier(tx_gpio, 2000);
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Test 3: PT2262 send
    f115_test_send_pt2262(rf, 0xFFFF, 3);
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Test 4: Raw pulse
    f115_test_send_pulse(rf, 500, 32);

    ESP_LOGI(TAG, "");
    ESP_LOGI(TAG, "################################");
    ESP_LOGI(TAG, "#   All F115 tests completed    #");
    ESP_LOGI(TAG, "################################");
}
