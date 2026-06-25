/**
 * 433MHz RF 收发控制模块
 *
 * 基于 ESP32 RMT 外设实现：
 * - PT2262 固定编码协议的编码发送和解码接收
 * - 原始信号录制回放（兼容非 PT2262 协议的遥控器）
 * - 动态信号学习，学习结果通过 MQTT 上报后端管理
 *
 * 硬件：F115 发射 + SYN480R 接收，ASK/OOK 基带信号
 */

#include "rf_control.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "rf_control";

/* ========== PT2262 协议时序定义（单位：微秒） ========== */

#define PT2262_SHORT_US    320    // 短脉冲/间隔
#define PT2262_LONG_US     960    // 长脉冲/间隔
#define PT2262_SYNC_HIGH   320    // 同步头高电平
#define PT2262_SYNC_LOW    10000  // 同步头低电平（长间隔）
#define PT2262_BIT_COUNT   16     // 12位地址 + 4位数据
#define PT2262_REPEAT      4      // 帧重复次数
#define PT2262_DECODE_MARGIN 150  // 解码容差

// RMT ticks (1MHz resolution, 1 tick = 1us)
#define SHORT_TICK  PT2262_SHORT_US
#define LONG_TICK   PT2262_LONG_US
#define SYNC_H_TICK PT2262_SYNC_HIGH
#define SYNC_L_TICK PT2262_SYNC_LOW

/* ========== PT2262 编码器 ========== */

// PT2262 bit encoding:
// '0': short high + short low
// '1': short high + long low
// 'F': long high + short low

typedef struct {
    rmt_encoder_t base;
    rmt_encoder_t *copy_encoder;
    rmt_symbol_word_t bit0_symbol;
    rmt_symbol_word_t bit1_symbol;
    rmt_symbol_word_t sync_symbol;
    rmt_symbol_word_t end_symbol;
    int state;
    int repeat_count;
} rmt_pt2262_encoder_t;

static size_t pt2262_encode(rmt_encoder_t *encoder, rmt_channel_handle_t channel,
                             const void *primary_data, size_t data_size, rmt_encode_state_t *ret_state)
{
    rmt_pt2262_encoder_t *enc = __containerof(encoder, rmt_pt2262_encoder_t, base);
    rmt_encode_state_t session_state = RMT_ENCODING_RESET;
    rmt_encode_state_t state = RMT_ENCODING_RESET;
    size_t encoded = 0;
    const rf_pt2262_code_t *code = (rf_pt2262_code_t *)primary_data;
    uint16_t bits = code->code;

    switch (enc->state) {
    case 0: { // 发送 16 位数据
        rmt_symbol_word_t symbols[PT2262_BIT_COUNT];
        for (int i = 0; i < PT2262_BIT_COUNT; i++) {
            int bit_val = (bits >> (PT2262_BIT_COUNT - 1 - i)) & 1;
            // PT2262 只用 0 和 1，不支持 F (float)
            symbols[i] = bit_val ? enc->bit1_symbol : enc->bit0_symbol;
        }
        encoded += enc->copy_encoder->encode(enc->copy_encoder, channel,
                    symbols, sizeof(symbols), &session_state);
        if (session_state & RMT_ENCODING_COMPLETE) enc->state = 1;
        if (session_state & RMT_ENCODING_MEM_FULL) { state |= RMT_ENCODING_MEM_FULL; goto out; }
    }
    // fall-through
    case 1: // 发送同步头
        encoded += enc->copy_encoder->encode(enc->copy_encoder, channel,
                    &enc->sync_symbol, sizeof(rmt_symbol_word_t), &session_state);
        if (session_state & RMT_ENCODING_COMPLETE) {
            enc->repeat_count++;
            if (enc->repeat_count >= PT2262_REPEAT) {
                enc->state = RMT_ENCODING_RESET;
                enc->repeat_count = 0;
                state |= RMT_ENCODING_COMPLETE;
            } else {
                enc->state = 0; // 重复发送
            }
        }
        if (session_state & RMT_ENCODING_MEM_FULL) { state |= RMT_ENCODING_MEM_FULL; goto out; }
        break;
    }
out:
    *ret_state = state;
    return encoded;
}

static esp_err_t pt2262_enc_del(rmt_encoder_t *encoder)
{
    rmt_pt2262_encoder_t *enc = __containerof(encoder, rmt_pt2262_encoder_t, base);
    rmt_del_encoder(enc->copy_encoder);
    free(enc);
    return ESP_OK;
}

static esp_err_t pt2262_enc_reset(rmt_encoder_t *encoder)
{
    rmt_pt2262_encoder_t *enc = __containerof(encoder, rmt_pt2262_encoder_t, base);
    rmt_encoder_reset(enc->copy_encoder);
    enc->state = RMT_ENCODING_RESET;
    enc->repeat_count = 0;
    return ESP_OK;
}

static esp_err_t create_pt2262_encoder(rmt_encoder_handle_t *ret_encoder)
{
    rmt_pt2262_encoder_t *enc = rmt_alloc_encoder_mem(sizeof(rmt_pt2262_encoder_t));
    if (!enc) return ESP_ERR_NO_MEM;

    enc->base.encode = pt2262_encode;
    enc->base.del = pt2262_enc_del;
    enc->base.reset = pt2262_enc_reset;
    enc->state = RMT_ENCODING_RESET;
    enc->repeat_count = 0;

    rmt_copy_encoder_config_t copy_cfg = {};
    ESP_ERROR_CHECK(rmt_new_copy_encoder(&copy_cfg, &enc->copy_encoder));

    // Bit 0: short high + short low
    enc->bit0_symbol = (rmt_symbol_word_t) {
        .level0 = 1, .duration0 = SHORT_TICK,
        .level1 = 0, .duration1 = SHORT_TICK,
    };
    // Bit 1: short high + long low
    enc->bit1_symbol = (rmt_symbol_word_t) {
        .level0 = 1, .duration0 = SHORT_TICK,
        .level1 = 0, .duration1 = LONG_TICK,
    };
    // Sync: short high + very long low
    enc->sync_symbol = (rmt_symbol_word_t) {
        .level0 = 1, .duration0 = SYNC_H_TICK,
        .level1 = 0, .duration1 = SYNC_L_TICK,
    };

    *ret_encoder = &enc->base;
    return ESP_OK;
}

/* ========== 原始信号编码器 ========== */

typedef struct {
    rmt_encoder_t base;
    rmt_encoder_t *copy_encoder;
} rmt_raw_encoder_t;

static size_t raw_encode(rmt_encoder_t *encoder, rmt_channel_handle_t channel,
                          const void *primary_data, size_t data_size, rmt_encode_state_t *ret_state)
{
    rmt_raw_encoder_t *raw_enc = __containerof(encoder, rmt_raw_encoder_t, base);
    return raw_enc->copy_encoder->encode(raw_enc->copy_encoder, channel, primary_data, data_size, ret_state);
}

static esp_err_t raw_del(rmt_encoder_t *encoder)
{
    rmt_raw_encoder_t *raw_enc = __containerof(encoder, rmt_raw_encoder_t, base);
    rmt_del_encoder(raw_enc->copy_encoder);
    free(raw_enc);
    return ESP_OK;
}

static esp_err_t raw_reset(rmt_encoder_t *encoder)
{
    rmt_raw_encoder_t *raw_enc = __containerof(encoder, rmt_raw_encoder_t, base);
    rmt_encoder_reset(raw_enc->copy_encoder);
    return ESP_OK;
}

static esp_err_t create_raw_encoder(rmt_encoder_handle_t *ret_encoder)
{
    rmt_raw_encoder_t *enc = rmt_alloc_encoder_mem(sizeof(rmt_raw_encoder_t));
    if (!enc) return ESP_ERR_NO_MEM;

    enc->base.encode = raw_encode;
    enc->base.del = raw_del;
    enc->base.reset = raw_reset;

    rmt_copy_encoder_config_t copy_cfg = {};
    ESP_ERROR_CHECK(rmt_new_copy_encoder(&copy_cfg, &enc->copy_encoder));

    *ret_encoder = &enc->base;
    return ESP_OK;
}

/* ========== RMT 接收回调 ========== */

static bool rx_done_cb(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *edata, void *user_data)
{
    BaseType_t woke = pdFALSE;
    QueueHandle_t q = (QueueHandle_t)user_data;
    xQueueSendFromISR(q, edata, &woke);
    return woke == pdTRUE;
}

/* ========== PT2262 解码 ========== */

static bool pt2262_in_range(uint32_t dur, uint32_t spec)
{
    return (dur < spec + PT2262_DECODE_MARGIN) && (dur > spec - PT2262_DECODE_MARGIN);
}

static int pt2262_decode_bit(const rmt_symbol_word_t *s)
{
    // Bit 0: short high + short low
    if (pt2262_in_range(s->duration0, SHORT_TICK) && pt2262_in_range(s->duration1, SHORT_TICK))
        return 0;
    // Bit 1: short high + long low
    if (pt2262_in_range(s->duration0, SHORT_TICK) && pt2262_in_range(s->duration1, LONG_TICK))
        return 1;
    // F (float): long high + short low
    if (pt2262_in_range(s->duration0, LONG_TICK) && pt2262_in_range(s->duration1, SHORT_TICK))
        return 2; // Float bit, treat as special
    return -1;
}

static bool pt2262_decode_frame(const rmt_symbol_word_t *symbols, size_t count,
                                uint16_t *code, bool *has_float)
{
    if (count != PT2262_BIT_COUNT) return false;

    uint16_t result = 0;
    bool float_seen = false;
    for (int i = 0; i < PT2262_BIT_COUNT; i++) {
        int bit = pt2262_decode_bit(&symbols[i]);
        if (bit < 0) return false;
        if (bit == 2) float_seen = true;
        result = (result << 1) | (bit == 1 ? 1 : 0);
    }
    if (has_float) *has_float = float_seen;
    *code = result;
    return true;
}

/* ========== 信号学习 ========== */

#define RF_SYMBOL_MIN_US  200   // 有效符号最小脉宽，低于此视为噪声
#define RF_SYNC_GAP_MIN_US 3000 // 重复帧同步间隔下限

static bool detect_repeating_frame(const rmt_symbol_word_t *symbols, size_t count,
                                    rmt_symbol_word_t *out, size_t *out_count);

static bool symbol_has_sync_gap(const rmt_symbol_word_t *s)
{
    return (s->level0 == 0 && s->duration0 >= RF_SYNC_GAP_MIN_US) ||
           (s->level1 == 0 && s->duration1 >= RF_SYNC_GAP_MIN_US);
}

static bool try_pt2262_frame(const rmt_symbol_word_t *symbols, uint16_t *code,
                             bool *float_seen)
{
    bool has_float = false;
    if (!pt2262_decode_frame(symbols, PT2262_BIT_COUNT, code, &has_float)) {
        return false;
    }
    if (has_float) {
        if (float_seen) *float_seen = true;
        return false;
    }
    return true;
}

static bool pt2262_decode_from_capture(const rmt_symbol_word_t *symbols, size_t count,
                                       uint16_t *code, bool *float_seen)
{
    if (float_seen) *float_seen = false;

    if (count == PT2262_BIT_COUNT && try_pt2262_frame(symbols, code, float_seen)) {
        return true;
    }

    for (size_t i = 0; i < count; i++) {
        if (!symbol_has_sync_gap(&symbols[i])) continue;

        if (i >= PT2262_BIT_COUNT &&
            try_pt2262_frame(&symbols[i - PT2262_BIT_COUNT], code, float_seen)) {
            return true;
        }
        if (i + 1 + PT2262_BIT_COUNT <= count &&
            try_pt2262_frame(&symbols[i + 1], code, float_seen)) {
            return true;
        }
    }

    return false;
}

static esp_err_t rf_learn_one(rf_control_t *rf, rf_learn_result_t *result, uint32_t timeout_ms)
{
    rmt_symbol_word_t buf[RF_RAW_SYMBOLS_MAX];
    rmt_receive_config_t rx_cfg = {
        .signal_range_min_ns = 3000,    // RMT 硬件上限 3187ns
        .signal_range_max_ns = 15000000, // 15ms - 覆盖 PT2262 同步头
    };

    int64_t t0 = esp_timer_get_time();

    xQueueReset(rf->rx_queue);
    esp_err_t ret = rmt_receive(rf->rx_channel, buf, sizeof(buf), &rx_cfg);
    if (ret != ESP_OK) {
        rmt_disable(rf->rx_channel);
        rmt_enable(rf->rx_channel);
        xQueueReset(rf->rx_queue);
        ret = rmt_receive(rf->rx_channel, buf, sizeof(buf), &rx_cfg);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "rmt_receive failed after reset: 0x%x", ret);
            return ret;
        }
    }

    rmt_rx_done_event_data_t rx_data;
    if (xQueueReceive(rf->rx_queue, &rx_data, pdMS_TO_TICKS(timeout_ms)) != pdPASS) {
        return ESP_ERR_TIMEOUT;
    }

    int64_t capture_us = esp_timer_get_time() - t0;

    // 软件过滤：剔除短脉宽噪声符号
    rmt_symbol_word_t filtered[RF_RAW_SYMBOLS_MAX];
    size_t fcount = 0;
    for (size_t i = 0; i < rx_data.num_symbols; i++) {
        rmt_symbol_word_t *s = &rx_data.received_symbols[i];
        if (s->duration0 >= RF_SYMBOL_MIN_US && s->duration1 >= RF_SYMBOL_MIN_US) {
            filtered[fcount++] = *s;
        }
    }
    ESP_LOGI(TAG, "Captured %zu symbols, filtered to %zu (%lldms)",
             rx_data.num_symbols, fcount, capture_us / 1000);

    if (fcount == 0) return ESP_ERR_INVALID_RESPONSE;

    // 先尝试 PT2262 协议解码：RMT 一次捕获通常包含同步头和多次重复帧
    uint16_t code;
    bool pt2262_float_seen = false;
    if (pt2262_decode_from_capture(filtered, fcount, &code, &pt2262_float_seen)) {
        result->protocol = RF_PROTOCOL_PT2262;
        result->pt2262_code = code;
        ESP_LOGI(TAG, "PT2262 learned: code=0x%04X", code);
        return ESP_OK;
    }
    if (pt2262_float_seen) {
        ESP_LOGI(TAG, "PT2262 tri-state frame detected, saving as RAW to preserve F bits");
    }

    // PT2262 解码失败，在捕获内检测重复帧（真实信号会重复，噪声不会）
    if (fcount < 16 || fcount > RF_RAW_SYMBOLS_MAX) {
        ESP_LOGW(TAG, "Filtered symbol count %zu too low (noise?)", fcount);
        return ESP_ERR_INVALID_RESPONSE;
    }

    rmt_symbol_word_t frame[RF_RAW_SYMBOLS_MAX];
    size_t frame_count = 0;
    if (detect_repeating_frame(filtered, fcount, frame, &frame_count)) {
        memcpy(result->raw_symbols, frame, frame_count * sizeof(rmt_symbol_word_t));
        result->raw_symbol_count = frame_count;
        result->protocol = RF_PROTOCOL_RAW;
        ESP_LOGI(TAG, "Raw RF frame detected (%zu symbols, repeated in capture)", frame_count);
        return ESP_OK;
    }

    ESP_LOGW(TAG, "No repeating frame found in %zu symbols (noise?)", fcount);
    return ESP_ERR_INVALID_RESPONSE;
}

/* ========== 公共 API ========== */

esp_err_t rf_control_init(rf_control_t *rf, int tx_gpio, int rx_gpio)
{
    memset(rf, 0, sizeof(*rf));
    rf->tx_gpio = tx_gpio;
    rf->rx_gpio = rx_gpio;

    // RMT 发送通道（无载波调制 - ASK/OOK 基带）
    rmt_tx_channel_config_t tx_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RF_RESOLUTION_HZ,
        .mem_block_symbols = 64,
        .trans_queue_depth = 4,
        .gpio_num = tx_gpio,
    };
    ESP_ERROR_CHECK(rmt_new_tx_channel(&tx_cfg, &rf->tx_channel));

    // RMT 接收通道（3 个内存块 = 192 符号，容纳多个完整帧用于重复检测）
    rmt_rx_channel_config_t rx_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RF_RESOLUTION_HZ,
        .mem_block_symbols = 192,
        .gpio_num = rx_gpio,
    };
    ESP_ERROR_CHECK(rmt_new_rx_channel(&rx_cfg, &rf->rx_channel));

    // 接收回调
    rf->rx_queue = xQueueCreate(4, sizeof(rmt_rx_done_event_data_t));
    rmt_rx_event_callbacks_t cbs = { .on_recv_done = rx_done_cb };
    ESP_ERROR_CHECK(rmt_rx_register_event_callbacks(rf->rx_channel, &cbs, rf->rx_queue));

    // 创建编码器
    ESP_ERROR_CHECK(create_pt2262_encoder(&rf->pt2262_encoder));
    ESP_ERROR_CHECK(create_raw_encoder(&rf->raw_encoder));

    // 使能通道
    ESP_ERROR_CHECK(rmt_enable(rf->tx_channel));
    ESP_ERROR_CHECK(rmt_enable(rf->rx_channel));

    ESP_LOGI(TAG, "RF control initialized (TX=%d, RX=%d)", tx_gpio, rx_gpio);
    return ESP_OK;
}

#define NOISE_RETRY_DELAY_MS  35  // 检测到噪声后的重试间隔
#define MATCH_SYMBOL_TOLERANCE_PCT 30  // 逐符号脉宽容差百分比

// 检查两个符号的脉宽是否在容差范围内
static bool symbol_durations_match(uint32_t a, uint32_t b)
{
    if (a == 0 && b == 0) return true;
    uint32_t avg = (a + b) / 2;
    int32_t diff = (int32_t)a - (int32_t)b;
    int32_t tolerance = (int32_t)(avg * MATCH_SYMBOL_TOLERANCE_PCT / 100);
    return diff >= -tolerance && diff <= tolerance;
}

static bool frame_symbols_match(const rmt_symbol_word_t *symbols, size_t a, size_t b, size_t len)
{
    int mismatch = 0;
    for (size_t k = 0; k < len; k++) {
        const rmt_symbol_word_t *sa = &symbols[a + k];
        const rmt_symbol_word_t *sb = &symbols[b + k];
        if (sa->level0 != sb->level0 || sa->level1 != sb->level1 ||
            !symbol_durations_match(sa->duration0, sb->duration0) ||
            !symbol_durations_match(sa->duration1, sb->duration1)) {
            mismatch++;
        }
    }
    return mismatch <= (int)(len / 5) + 1;
}

// 在一次捕获内检测重复帧（通过同步脉冲定位帧边界）
static bool detect_repeating_frame(const rmt_symbol_word_t *symbols, size_t count,
                                    rmt_symbol_word_t *out, size_t *out_count)
{
    // 找到所有同步间隔（长低电平，远大于常规数据脉冲 ~250-1000us）
    size_t sync_pos[32];
    size_t num_syncs = 0;
    for (size_t i = 0; i < count && num_syncs < 32; i++) {
        if (symbol_has_sync_gap(&symbols[i])) {
            sync_pos[num_syncs++] = i;
        }
    }

    if (num_syncs < 2) {
        ESP_LOGD(TAG, "Only %zu sync pulses found", num_syncs);
        return false;
    }

    // 逐个尝试相邻同步脉冲的间距作为候选帧长
    // 允许在有多个干扰信号时仍能提取有效帧
    for (size_t i = 0; i < num_syncs - 1; i++) {
        size_t frame_len = sync_pos[i + 1] - sync_pos[i];
        if (frame_len < 6 || frame_len > count / 2) continue;

        // 帧数据从 sync_pos[i]+1 开始
        size_t start = sync_pos[i] + 1;

        if (start + 2 * frame_len <= count &&
            frame_symbols_match(symbols, start, start + frame_len, frame_len)) {
            ESP_LOGI(TAG, "Sync pulses: %zu, frame_len: %zu (pair %zu)", num_syncs, frame_len, i);
            memcpy(out, &symbols[start], frame_len * sizeof(rmt_symbol_word_t));
            *out_count = frame_len;
            return true;
        }

        if (start >= frame_len && start + frame_len <= count &&
            frame_symbols_match(symbols, start - frame_len, start, frame_len)) {
            ESP_LOGI(TAG, "Sync pulses: %zu, frame_len: %zu (pair %zu)", num_syncs, frame_len, i);
            memcpy(out, &symbols[start], frame_len * sizeof(rmt_symbol_word_t));
            *out_count = frame_len;
            return true;
        }
    }

    ESP_LOGD(TAG, "No consistent frame found among %zu sync pulses", num_syncs);
    return false;
}

esp_err_t rf_learn_signal(rf_control_t *rf, rf_learn_result_t *result, uint32_t timeout_ms)
{
    if (!result) return ESP_ERR_INVALID_ARG;
    memset(result, 0, sizeof(*result));
    ESP_LOGI(TAG, "Learning signal - press remote within %lu ms...", timeout_ms);

    if (rf->learn_notify) rf->learn_notify(rf->learn_notify_ctx, true);

    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    esp_err_t ret = ESP_ERR_TIMEOUT;

    while (esp_timer_get_time() < deadline) {
        int64_t remain_us = deadline - esp_timer_get_time();
        if (remain_us <= 0) break;

        ret = rf_learn_one(rf, result, (uint32_t)(remain_us / 1000));
        if (ret == ESP_OK) break;
        if (ret == ESP_ERR_INVALID_RESPONSE) {
            vTaskDelay(pdMS_TO_TICKS(NOISE_RETRY_DELAY_MS));
            continue;
        }
        // ESP_ERR_TIMEOUT 或其他错误
        break;
    }

    if (ret == ESP_OK) {
        if (result->protocol == RF_PROTOCOL_PT2262) {
            ESP_LOGI(TAG, "Learned: PT2262 code=0x%04X", result->pt2262_code);
        } else {
            ESP_LOGI(TAG, "Learned: RAW %zu symbols", result->raw_symbol_count);
            for (size_t i = 0; i < result->raw_symbol_count; i++) {
                ESP_LOGI(TAG, "  [%zu] %d/%luus  %d/%luus", i,
                    result->raw_symbols[i].level0, result->raw_symbols[i].duration0,
                    result->raw_symbols[i].level1, result->raw_symbols[i].duration1);
            }
        }
    } else {
        ESP_LOGW(TAG, "Learn failed (0x%x)", ret);
    }
    if (rf->learn_notify) rf->learn_notify(rf->learn_notify_ctx, false);
    return ret;
}

// 发送 PT2262 编码
esp_err_t rf_send_pt2262(rf_control_t *rf, uint16_t code)
{
    rf_pt2262_code_t scan = { .code = code };
    rmt_transmit_config_t tx_cfg = { .loop_count = 0 };
    esp_err_t ret = rmt_transmit(rf->tx_channel, rf->pt2262_encoder, &scan, sizeof(scan), &tx_cfg);
    if (ret == ESP_OK) ESP_LOGI(TAG, "PT2262 sent: code=0x%04X", code);
    return ret;
}

// 回放原始波形
esp_err_t rf_send_raw(rf_control_t *rf, const rmt_symbol_word_t *symbols, size_t count)
{
    rmt_transmit_config_t tx_cfg = { .loop_count = 0 };
    const int repeats = 5;
    for (int i = 0; i < repeats; i++) {
        esp_err_t ret = rmt_transmit(rf->tx_channel, rf->raw_encoder,
                                      symbols, count * sizeof(rmt_symbol_word_t), &tx_cfg);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Raw RF send failed at repeat %d", i);
            return ret;
        }
        rmt_tx_wait_all_done(rf->tx_channel, -1);
    }
    ESP_LOGI(TAG, "Raw RF sent (%zu symbols x %d)", count, repeats);
    return ESP_OK;
}
