#pragma once

#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_rx.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#define RF_RESOLUTION_HZ 1000000  // 1MHz, 1 tick = 1us
#define RF_RAW_SYMBOLS_MAX 256

#define RF_PROTOCOL_PT2262 0
#define RF_PROTOCOL_RAW    1

typedef struct {
    uint16_t code;
} rf_pt2262_code_t;

typedef struct {
    int protocol;                               // RF_PROTOCOL_PT2262 or RF_PROTOCOL_RAW
    uint16_t pt2262_code;                       // valid when protocol == PT2262
    rmt_symbol_word_t raw_symbols[RF_RAW_SYMBOLS_MAX]; // valid when protocol == RAW
    size_t raw_symbol_count;
} rf_learn_result_t;

typedef void (*rf_learn_notify_t)(void *ctx, bool learning);

typedef struct {
    rmt_channel_handle_t tx_channel;
    rmt_channel_handle_t rx_channel;
    rmt_encoder_handle_t pt2262_encoder;
    rmt_encoder_handle_t raw_encoder;
    QueueHandle_t rx_queue;
    int tx_gpio;
    int rx_gpio;
    rf_learn_notify_t learn_notify;   // 学习前后回调（暂停/恢复调试等）
    void *learn_notify_ctx;
} rf_control_t;

esp_err_t rf_control_init(rf_control_t *rf, int tx_gpio, int rx_gpio);
esp_err_t rf_learn_signal(rf_control_t *rf, rf_learn_result_t *result, uint32_t timeout_ms);
esp_err_t rf_send_pt2262(rf_control_t *rf, uint16_t code);
esp_err_t rf_send_raw(rf_control_t *rf, const rmt_symbol_word_t *symbols, size_t count);
