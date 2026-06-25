#pragma once

#include "driver/rmt_rx.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "rf_control.h"

/* SYN480R debug verbosity levels */
typedef enum {
    SYN480R_DEBUG_NONE = 0,    // 关闭调试
    SYN480R_DEBUG_BASIC = 1,   // 基础：信号统计摘要
    SYN480R_DEBUG_VERBOSE = 2, // 详细：脉冲宽度直方图 + 原始符号
    SYN480R_DEBUG_RAW = 3,     // 原始：完整符号转储
} syn480r_debug_level_t;

/* Pulse width statistics */
typedef struct {
    uint32_t min_us;           // 最小脉宽
    uint32_t max_us;           // 最大脉宽
    uint32_t avg_us;           // 平均脉宽
    uint32_t count;            // 总脉冲数
    uint32_t noise_count;      // 噪声脉冲数 (< threshold)
    float signal_ratio;        // 信号占比 (0.0~1.0)
} syn480r_pulse_stats_t;

/* Continuous monitoring stats */
typedef struct {
    uint32_t total_frames;     // 接收到的帧数
    uint32_t valid_frames;     // 有效 PT2262 帧
    uint32_t noise_frames;     // 噪声帧
    uint32_t timeout_count;    // 超时次数
    uint32_t last_code;        // 最后解码的 PT2262 编码
    int64_t last_signal_us;    // 最后信号时间戳 (us)
} syn480r_monitor_stats_t;

typedef struct {
    syn480r_debug_level_t level;
    int rx_gpio;
    rf_control_t *rf;          // 可选：用于 RMT 符号捕获
    TaskHandle_t monitor_task; // 监控任务句柄
    TaskHandle_t stop_waiter;  // 等待监控任务退出的任务
    bool running;
    syn480r_monitor_stats_t stats;
} syn480r_debug_t;

/**
 * @brief Initialize SYN480R debug module
 * @param dbg     Debug context
 * @param level   Debug verbosity level
 * @param rx_gpio SYN480R DO pin GPIO number
 * @param rf      Optional rf_control_t for RMT-based capture (NULL for GPIO polling only)
 */
esp_err_t syn480r_debug_init(syn480r_debug_t *dbg, syn480r_debug_level_t level,
                              int rx_gpio, rf_control_t *rf);

/**
 * @brief Start continuous monitoring task
 * @param dbg      Debug context
 * @param period_ms Print interval in milliseconds (0 = default 1000ms)
 */
esp_err_t syn480r_debug_start(syn480r_debug_t *dbg, uint32_t period_ms);

/**
 * @brief Stop monitoring task
 */
esp_err_t syn480r_debug_stop(syn480r_debug_t *dbg);

/**
 * @brief Capture and analyze a single frame of RMT symbols
 * @param dbg     Debug context (must have rf set)
 * @param timeout_ms Timeout for capture
 * @param stats   Output pulse statistics (can be NULL)
 */
esp_err_t syn480r_debug_capture(syn480r_debug_t *dbg, uint32_t timeout_ms,
                                 syn480r_pulse_stats_t *stats);

/**
 * @brief Dump raw RMT symbols to log
 * @param symbols  Symbol array
 * @param count    Symbol count
 * @param max_dump Maximum symbols to dump (0 = all)
 */
void syn480r_dump_symbols(const rmt_symbol_word_t *symbols, size_t count, size_t max_dump);

/**
 * @brief Print pulse width histogram
 * @param symbols Symbol array
 * @param count   Symbol count
 */
void syn480r_print_histogram(const rmt_symbol_word_t *symbols, size_t count);

/**
 * @brief GPIO polling mode: measure noise floor
 * @param rx_gpio  GPIO number
 * @param duration_ms Measurement duration in ms
 */
void syn480r_measure_noise_floor(int rx_gpio, uint32_t duration_ms);

/**
 * @brief Print monitor statistics summary
 */
void syn480r_debug_print_stats(const syn480r_debug_t *dbg);

/**
 * @brief Set debug level at runtime
 */
void syn480r_debug_set_level(syn480r_debug_t *dbg, syn480r_debug_level_t level);
