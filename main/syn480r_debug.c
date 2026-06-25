/**
 * SYN480R 433MHz 接收模块硬件调试工具
 *
 * 功能：
 * - GPIO 电平轮询：噪声底噪测量、信号/噪声比例
 * - RMT 符号捕获：原始脉冲时序转储
 * - 脉冲宽度统计：最小/最大/平均、直方图
 * - 持续监控：帧计数、有效/噪声帧统计
 */

#include "syn480r_debug.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include <string.h>
#include <math.h>

static const char *TAG = "syn480r_debug";

#define NOISE_PULSE_US  100     // 低于此宽度视为噪声
#define HIST_BINS       10      // 直方图桶数
#define MONITOR_STACK   4096
#define MONITOR_PRIO    1
#define DEFAULT_PERIOD  1000    // 默认打印间隔 ms

/* ========== 内部：GPIO 轮询辅助 ========== */

static void gpio_poll_stats(int gpio, uint32_t duration_ms,
                             uint32_t *transitions, uint32_t *high_ticks,
                             uint32_t *total_ticks)
{
    *transitions = 0;
    *high_ticks = 0;
    *total_ticks = 0;
    int last = gpio_get_level(gpio);

    // 100us 采样间隔
    uint32_t samples = duration_ms * 10;
    for (uint32_t i = 0; i < samples; i++) {
        int cur = gpio_get_level(gpio);
        if (cur != last) (*transitions)++;
        if (cur) (*high_ticks)++;
        last = cur;
        (*total_ticks)++;
        esp_rom_delay_us(100);
    }
}

/* ========== 噪声底噪测量 ========== */

void syn480r_measure_noise_floor(int rx_gpio, uint32_t duration_ms)
{
    ESP_LOGI(TAG, "=== Noise Floor Measurement (GPIO%d, %lu ms) ===", rx_gpio, duration_ms);
    ESP_LOGI(TAG, "Ensure NO remote is pressed during measurement.");

    // 配置 GPIO 为输入
    gpio_config_t io_cfg = {
        .pin_bit_mask = 1ULL << rx_gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_cfg);

    uint32_t transitions, high_ticks, total_ticks;
    gpio_poll_stats(rx_gpio, duration_ms, &transitions, &high_ticks, &total_ticks);

    float high_pct = (float)high_ticks / total_ticks * 100.0f;
    float trans_per_sec = (float)transitions / (duration_ms / 1000.0f);

    ESP_LOGI(TAG, "--- Noise Floor Results ---");
    ESP_LOGI(TAG, "  Transitions:    %lu  (%.1f/sec)", transitions, trans_per_sec);
    ESP_LOGI(TAG, "  High level:     %.1f%%", high_pct);
    ESP_LOGI(TAG, "  Diagnosis:      %s", trans_per_sec < 50 ? "CLEAN" :
                                          trans_per_sec < 500 ? "MODERATE NOISE" : "HIGH NOISE");
    ESP_LOGI(TAG, "  Recommendation: %s", trans_per_sec < 50 ? "OK for normal operation" :
                                          "Check antenna wiring, add decoupling capacitor");
}

/* ========== 符号转储 ========== */

void syn480r_dump_symbols(const rmt_symbol_word_t *symbols, size_t count, size_t max_dump)
{
    size_t dump_count = (max_dump > 0 && max_dump < count) ? max_dump : count;
    ESP_LOGI(TAG, "=== Symbol Dump (%zu/%zu) ===", dump_count, count);
    ESP_LOGI(TAG, "  %-6s %-8s %-5s %-8s %-5s", "Index", "Dur0(us)", "Lvl0", "Dur1(us)", "Lvl1");
    ESP_LOGI(TAG, "  %-6s %-8s %-5s %-8s %-5s", "-----", "--------", "-----", "--------", "-----");
    for (size_t i = 0; i < dump_count; i++) {
        ESP_LOGI(TAG, "  %-6zu %-8lu %-5d %-8lu %-5d",
            i,
            symbols[i].duration0, symbols[i].level0,
            symbols[i].duration1, symbols[i].level1);
    }
    if (dump_count < count) {
        ESP_LOGI(TAG, "  ... (%zu more symbols omitted)", count - dump_count);
    }
}

/* ========== 脉冲宽度直方图 ========== */

void syn480r_print_histogram(const rmt_symbol_word_t *symbols, size_t count)
{
    if (count == 0) {
        ESP_LOGI(TAG, "No symbols for histogram.");
        return;
    }

    // 收集所有脉宽
    uint32_t min_dur = UINT32_MAX, max_dur = 0;
    for (size_t i = 0; i < count; i++) {
        uint32_t d0 = symbols[i].duration0;
        uint32_t d1 = symbols[i].duration1;
        if (d0 < min_dur) min_dur = d0;
        if (d1 < min_dur) min_dur = d1;
        if (d0 > max_dur) max_dur = d0;
        if (d1 > max_dur) max_dur = d1;
    }

    if (max_dur <= min_dur) {
        ESP_LOGI(TAG, "All pulses uniform: %lu us", min_dur);
        return;
    }

    // 构建直方图
    uint32_t bin_size = (max_dur - min_dur) / HIST_BINS + 1;
    uint32_t bins[HIST_BINS] = {0};
    uint32_t noise_count = 0;

    for (size_t i = 0; i < count; i++) {
        if (symbols[i].duration0 >= NOISE_PULSE_US) {
            uint32_t idx = (symbols[i].duration0 - min_dur) / bin_size;
            if (idx >= HIST_BINS) idx = HIST_BINS - 1;
            bins[idx]++;
        } else {
            noise_count++;
        }
        if (symbols[i].duration1 >= NOISE_PULSE_US) {
            uint32_t idx = (symbols[i].duration1 - min_dur) / bin_size;
            if (idx >= HIST_BINS) idx = HIST_BINS - 1;
            bins[idx]++;
        } else {
            noise_count++;
        }
    }

    ESP_LOGI(TAG, "=== Pulse Width Histogram ===");
    ESP_LOGI(TAG, "  Range: %lu ~ %lu us, bin=%lu us, noise=%lu",
             min_dur, max_dur, bin_size, noise_count);
    for (int i = 0; i < HIST_BINS; i++) {
        uint32_t lo = min_dur + i * bin_size;
        uint32_t hi = lo + bin_size - 1;
        // ASCII bar (每个 # 代表 2 个脉冲)
        int bar_len = (bins[i] + 1) / 2;
        if (bar_len > 40) bar_len = 40;
        char bar[41] = {0};
        memset(bar, '#', bar_len);
        ESP_LOGI(TAG, "  %5lu-%-5lu us | %-40s (%lu)", lo, hi, bar, bins[i]);
    }

    // 检查 PT2262 特征脉冲
    uint32_t short_count = 0, long_count = 0, sync_count = 0;
    for (size_t i = 0; i < count; i++) {
        uint32_t d0 = symbols[i].duration0;
        uint32_t d1 = symbols[i].duration1;
        if (d0 >= 200 && d0 <= 450) short_count++;
        if (d0 >= 800 && d0 <= 1100) long_count++;
        if (d1 >= 8000) sync_count++;
        if (d1 >= 200 && d1 <= 450) short_count++;
        if (d1 >= 800 && d1 <= 1100) long_count++;
    }
    if (short_count > 5 && long_count > 3) {
        ESP_LOGI(TAG, "  PT2262 detected: short=%lu long=%lu sync=%lu",
                 short_count, long_count, sync_count);
    }
}

/* ========== 脉冲统计 ========== */

static void compute_pulse_stats(const rmt_symbol_word_t *symbols, size_t count,
                                  syn480r_pulse_stats_t *stats)
{
    memset(stats, 0, sizeof(*stats));
    stats->min_us = UINT32_MAX;

    uint64_t total_us = 0;
    for (size_t i = 0; i < count; i++) {
        uint32_t d0 = symbols[i].duration0;
        uint32_t d1 = symbols[i].duration1;
        if (d0 >= NOISE_PULSE_US) {
            if (d0 < stats->min_us) stats->min_us = d0;
            if (d0 > stats->max_us) stats->max_us = d0;
            total_us += d0;
            stats->count++;
        } else {
            stats->noise_count++;
        }
        if (d1 >= NOISE_PULSE_US) {
            if (d1 < stats->min_us) stats->min_us = d1;
            if (d1 > stats->max_us) stats->max_us = d1;
            total_us += d1;
            stats->count++;
        } else {
            stats->noise_count++;
        }
    }

    if (stats->count > 0) {
        stats->avg_us = (uint32_t)(total_us / stats->count);
        stats->signal_ratio = (float)stats->count / (stats->count + stats->noise_count);
    }
    if (stats->min_us == UINT32_MAX) stats->min_us = 0;
}

/* ========== RMT 捕获 ========== */

esp_err_t syn480r_debug_capture(syn480r_debug_t *dbg, uint32_t timeout_ms,
                                 syn480r_pulse_stats_t *stats)
{
    if (!dbg || !dbg->rf) return ESP_ERR_INVALID_ARG;
    if (dbg->level == SYN480R_DEBUG_NONE) return ESP_OK;

    rmt_symbol_word_t buf[RF_RAW_SYMBOLS_MAX];
    rmt_receive_config_t rx_cfg = {
        .signal_range_min_ns = 3000,
        .signal_range_max_ns = 15000000,
    };

    xQueueReset(dbg->rf->rx_queue);
    esp_err_t ret = rmt_receive(dbg->rf->rx_channel, buf, sizeof(buf), &rx_cfg);
    if (ret != ESP_OK) {
        rmt_disable(dbg->rf->rx_channel);
        rmt_enable(dbg->rf->rx_channel);
        xQueueReset(dbg->rf->rx_queue);
        ret = rmt_receive(dbg->rf->rx_channel, buf, sizeof(buf), &rx_cfg);
    }
    if (ret != ESP_OK) return ret;

    rmt_rx_done_event_data_t rx_data;
    if (xQueueReceive(dbg->rf->rx_queue, &rx_data, pdMS_TO_TICKS(timeout_ms)) != pdPASS) {
        dbg->stats.timeout_count++;
        return ESP_ERR_TIMEOUT;
    }

    dbg->stats.total_frames++;
    dbg->stats.last_signal_us = esp_timer_get_time();

    ESP_LOGI(TAG, "Captured %zu symbols", rx_data.num_symbols);

    // 过滤噪声
    rmt_symbol_word_t filtered[RF_RAW_SYMBOLS_MAX];
    size_t fcount = 0;
    for (size_t i = 0; i < rx_data.num_symbols; i++) {
        rmt_symbol_word_t *s = &rx_data.received_symbols[i];
        if (s->duration0 >= NOISE_PULSE_US && s->duration1 >= NOISE_PULSE_US) {
            filtered[fcount++] = *s;
        }
    }

    if (fcount == 0) {
        dbg->stats.noise_frames++;
        ESP_LOGW(TAG, "All symbols below noise threshold");
        return ESP_ERR_INVALID_RESPONSE;
    }

    // 统计
    syn480r_pulse_stats_t local_stats;
    syn480r_pulse_stats_t *out = stats ? stats : &local_stats;
    compute_pulse_stats(filtered, fcount, out);

    if (dbg->level >= SYN480R_DEBUG_BASIC) {
        ESP_LOGI(TAG, "--- Pulse Stats ---");
        ESP_LOGI(TAG, "  Symbols:   %zu raw, %zu filtered", rx_data.num_symbols, fcount);
        ESP_LOGI(TAG, "  Width:     min=%lu max=%lu avg=%lu us",
                 out->min_us, out->max_us, out->avg_us);
        ESP_LOGI(TAG, "  Signal:    %lu pulses, %.0f%% signal ratio",
                 out->count, out->signal_ratio * 100.0f);
        ESP_LOGI(TAG, "  Noise:     %lu noise pulses", out->noise_count);
    }

    if (dbg->level >= SYN480R_DEBUG_VERBOSE) {
        syn480r_print_histogram(filtered, fcount);
    }

    if (dbg->level >= SYN480R_DEBUG_RAW) {
        syn480r_dump_symbols(rx_data.received_symbols, rx_data.num_symbols, 0);
    }

    // 尝试 PT2262 解码
    if (fcount == 16) {
        // 内联简单 PT2262 检测
        bool looks_pt2262 = true;
        for (size_t i = 0; i < fcount; i++) {
            uint32_t d0 = filtered[i].duration0;
            uint32_t d1 = filtered[i].duration1;
            bool is_short = (d0 >= 200 && d0 <= 450);
            bool is_long = (d0 >= 800 && d0 <= 1200);
            if (!is_short && !is_long) { looks_pt2262 = false; break; }
            is_short = (d1 >= 200 && d1 <= 450);
            is_long = (d1 >= 800 && d1 <= 1200);
            if (!is_short && !is_long) { looks_pt2262 = false; break; }
        }
        if (looks_pt2262) {
            dbg->stats.valid_frames++;
            ESP_LOGI(TAG, "Frame looks like PT2262 (16 bits)");
        }
    }

    return ESP_OK;
}

/* ========== 持续监控任务 ========== */

static void monitor_task_func(void *arg)
{
    syn480r_debug_t *dbg = (syn480r_debug_t *)arg;
    ESP_LOGI(TAG, "Monitor started (GPIO%d, level=%d)",
             dbg->rx_gpio, dbg->level);

    while (dbg->running) {
        // GPIO 轮询统计（不触碰 RMT 通道，避免与业务逻辑冲突）
        if (dbg->level >= SYN480R_DEBUG_BASIC) {
            uint32_t trans, high, total;
            gpio_poll_stats(dbg->rx_gpio, 100, &trans, &high, &total);
            float high_pct = (float)high / total * 100.0f;
            float trans_per_sec = trans * 10.0f;  // 100ms 采样 → 换算到每秒

            const char *diagnosis = trans_per_sec < 50 ? "IDLE" :
                                    trans_per_sec < 200 ? "NOISE" :
                                    trans_per_sec < 2000 ? "SIGNAL?" : "STRONG";

            ESP_LOGI(TAG, "[GPIO%d] trans/sec=%.0f high=%.1f%% [%s]",
                     dbg->rx_gpio, trans_per_sec, high_pct, diagnosis);
        }

        vTaskDelay(pdMS_TO_TICKS(DEFAULT_PERIOD - 100));  // 扣除 100ms 采样时间
    }

    TaskHandle_t waiter = dbg->stop_waiter;
    dbg->monitor_task = NULL;
    dbg->stop_waiter = NULL;
    ESP_LOGI(TAG, "Monitor stopped.");
    if (waiter) {
        xTaskNotifyGive(waiter);
    }
    vTaskDelete(NULL);
}

/* ========== 公共 API ========== */

esp_err_t syn480r_debug_init(syn480r_debug_t *dbg, syn480r_debug_level_t level,
                              int rx_gpio, rf_control_t *rf)
{
    memset(dbg, 0, sizeof(*dbg));
    dbg->level = level;
    dbg->rx_gpio = rx_gpio;
    dbg->rf = rf;
    dbg->running = false;

    // 确保 GPIO 配置为输入
    gpio_config_t io_cfg = {
        .pin_bit_mask = 1ULL << rx_gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_cfg);

    ESP_LOGI(TAG, "SYN480R debug initialized (level=%d, GPIO%d)", level, rx_gpio);
    return ESP_OK;
}

esp_err_t syn480r_debug_start(syn480r_debug_t *dbg, uint32_t period_ms)
{
    if (!dbg || dbg->running || dbg->monitor_task) return ESP_ERR_INVALID_STATE;

    dbg->running = true;
    dbg->stop_waiter = NULL;
    memset(&dbg->stats, 0, sizeof(dbg->stats));

    BaseType_t ret = xTaskCreate(monitor_task_func, "syn480r_mon",
                                  MONITOR_STACK, dbg, MONITOR_PRIO, &dbg->monitor_task);
    if (ret != pdPASS) {
        dbg->running = false;
        ESP_LOGE(TAG, "Failed to create monitor task");
        return ESP_FAIL;
    }

    return ESP_OK;
}

esp_err_t syn480r_debug_stop(syn480r_debug_t *dbg)
{
    if (!dbg) return ESP_ERR_INVALID_ARG;
    if (!dbg->running && !dbg->monitor_task) return ESP_OK;

    TaskHandle_t task = dbg->monitor_task;
    dbg->running = false;

    if (task && task != xTaskGetCurrentTaskHandle()) {
        dbg->stop_waiter = xTaskGetCurrentTaskHandle();
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(DEFAULT_PERIOD + 300)) == 0) {
            ESP_LOGW(TAG, "Timed out waiting for monitor task to stop");
            return ESP_ERR_TIMEOUT;
        }
    }

    return ESP_OK;
}

void syn480r_debug_print_stats(const syn480r_debug_t *dbg)
{
    if (!dbg) return;
    ESP_LOGI(TAG, "=== SYN480R Monitor Stats ===");
    ESP_LOGI(TAG, "  Total frames:   %lu", dbg->stats.total_frames);
    ESP_LOGI(TAG, "  Valid frames:   %lu", dbg->stats.valid_frames);
    ESP_LOGI(TAG, "  Noise frames:   %lu", dbg->stats.noise_frames);
    ESP_LOGI(TAG, "  Timeouts:       %lu", dbg->stats.timeout_count);
    ESP_LOGI(TAG, "  Last code:      0x%04lX", dbg->stats.last_code);
    if (dbg->stats.last_signal_us > 0) {
        int64_t ago = (esp_timer_get_time() - dbg->stats.last_signal_us) / 1000;
        ESP_LOGI(TAG, "  Last signal:    %lld ms ago", ago);
    }
}

void syn480r_debug_set_level(syn480r_debug_t *dbg, syn480r_debug_level_t level)
{
    if (dbg) {
        dbg->level = level;
        ESP_LOGI(TAG, "Debug level set to %d", level);
    }
}
