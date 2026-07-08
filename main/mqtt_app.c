#include "mqtt_app.h"
#include "esp_log.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>

static const char *TAG = "mqtt_app";

#define RMT_DURATION_MAX_US 32767

typedef struct {
    int action;     // 0=learn, 1=send, 2=status
    int protocol;   // for send: RF_PROTOCOL_PT2262 or RF_PROTOCOL_RAW
    uint16_t pt2262_code;
    rmt_symbol_word_t raw_symbols[RF_RAW_SYMBOLS_MAX];
    size_t raw_symbol_count;
    uint32_t timeout_ms;
} cmd_msg_t;

static QueueHandle_t s_cmd_queue;

static esp_err_t publish_str(mqtt_app_t *app, const char *json)
{
    if (!app->client) return ESP_ERR_INVALID_STATE;
    int msg_id = esp_mqtt_client_publish(app->client, app->status_topic, json, 0, 1, 0);
    ESP_LOGI(TAG, "Publish: %s (msg_id=%d)", json, msg_id);
    return msg_id >= 0 ? ESP_OK : ESP_FAIL;
}

static void publish_learn_result(mqtt_app_t *app, const rf_learn_result_t *result)
{
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddStringToObject(resp, "status", "ok");
    cJSON_AddStringToObject(resp, "action", "learn");

    if (result->protocol == RF_PROTOCOL_PT2262) {
        cJSON_AddStringToObject(resp, "protocol", "PT2262");
        char code_hex[8];
        snprintf(code_hex, sizeof(code_hex), "0x%04X", result->pt2262_code);
        cJSON_AddStringToObject(resp, "code", code_hex);
    } else {
        cJSON_AddStringToObject(resp, "protocol", "RAW");
        cJSON_AddNumberToObject(resp, "symbol_count", (double)result->raw_symbol_count);
        cJSON *durations = cJSON_CreateArray();
        for (size_t i = 0; i < result->raw_symbol_count; i++) {
            cJSON *symbol = cJSON_CreateArray();
            cJSON_AddItemToArray(symbol, cJSON_CreateNumber((double)result->raw_symbols[i].level0));
            cJSON_AddItemToArray(symbol, cJSON_CreateNumber((double)result->raw_symbols[i].duration0));
            cJSON_AddItemToArray(symbol, cJSON_CreateNumber((double)result->raw_symbols[i].level1));
            cJSON_AddItemToArray(symbol, cJSON_CreateNumber((double)result->raw_symbols[i].duration1));
            cJSON_AddItemToArray(durations, symbol);
        }
        cJSON_AddItemToObject(resp, "durations", durations);
    }

    char *json = cJSON_PrintUnformatted(resp);
    if (!json) {
        publish_str(app, "{\"status\":\"error\",\"action\":\"learn\",\"message\":\"Out of memory building learn response\"}");
        cJSON_Delete(resp);
        return;
    }
    publish_str(app, json);
    cJSON_free(json);
    cJSON_Delete(resp);
}

static void worker_task(void *arg)
{
    mqtt_app_t *app = (mqtt_app_t *)arg;
    cmd_msg_t cmd;

    for (;;) {
        if (xQueueReceive(s_cmd_queue, &cmd, portMAX_DELAY) != pdPASS) continue;

        if (cmd.action == 0) {
            // learn
            rf_learn_result_t result;
            esp_err_t ret = rf_learn_signal(app->rf, &result, cmd.timeout_ms);
            if (ret == ESP_OK) {
                publish_learn_result(app, &result);
            } else {
                publish_str(app, "{\"status\":\"error\",\"action\":\"learn\",\"message\":\"Learn failed, no signal detected\"}");
            }
        } else if (cmd.action == 1) {
            // send
            esp_err_t ret;
            if (cmd.protocol == RF_PROTOCOL_PT2262) {
                ret = rf_send_pt2262(app->rf, cmd.pt2262_code);
            } else if (cmd.protocol == RF_PROTOCOL_RAW && cmd.raw_symbol_count > 0) {
                ret = rf_send_raw(app->rf, cmd.raw_symbols, cmd.raw_symbol_count);
            } else {
                publish_str(app, "{\"status\":\"error\",\"action\":\"send\",\"message\":\"Invalid signal data\"}");
                continue;
            }
            if (ret == ESP_OK) {
                publish_str(app, "{\"status\":\"ok\",\"action\":\"send\"}");
            } else {
                publish_str(app, "{\"status\":\"error\",\"action\":\"send\",\"message\":\"Send failed\"}");
            }
        } else if (cmd.action == 2) {
            // status
            publish_str(app, "{\"status\":\"online\"}");
        }
    }
}

static bool json_number_in_range(const cJSON *item, int min, int max, int *out)
{
    if (!item || !cJSON_IsNumber(item)) return false;
    int val = item->valueint;
    if (val < min || val > max) return false;
    *out = val;
    return true;
}

static int parse_durations(const cJSON *durations_arr, rmt_symbol_word_t *symbols, size_t *count)
{
    int n = cJSON_GetArraySize(durations_arr);
    if (n <= 0 || n > RF_RAW_SYMBOLS_MAX) return -1;

    for (int i = 0; i < n; i++) {
        cJSON *entry = cJSON_GetArrayItem(durations_arr, i);
        if (!cJSON_IsArray(entry)) return -1;

        int entry_len = cJSON_GetArraySize(entry);
        int l0 = 1;
        int l1 = 0;
        int d0 = 0;
        int d1 = 0;

        if (entry_len == 2) {
            if (!json_number_in_range(cJSON_GetArrayItem(entry, 0), 1, RMT_DURATION_MAX_US, &d0) ||
                !json_number_in_range(cJSON_GetArrayItem(entry, 1), 1, RMT_DURATION_MAX_US, &d1)) {
                return -1;
            }
        } else if (entry_len == 4) {
            if (!json_number_in_range(cJSON_GetArrayItem(entry, 0), 0, 1, &l0) ||
                !json_number_in_range(cJSON_GetArrayItem(entry, 1), 1, RMT_DURATION_MAX_US, &d0) ||
                !json_number_in_range(cJSON_GetArrayItem(entry, 2), 0, 1, &l1) ||
                !json_number_in_range(cJSON_GetArrayItem(entry, 3), 1, RMT_DURATION_MAX_US, &d1)) {
                return -1;
            }
        } else {
            return -1;
        }

        symbols[i].level0 = l0;
        symbols[i].duration0 = d0;
        symbols[i].level1 = l1;
        symbols[i].duration1 = d1;
    }
    *count = n;
    return 0;
}

static void handle_command(mqtt_app_t *app, const char *data, int len)
{
    cJSON *root = cJSON_ParseWithLength(data, len);
    if (!root) {
        publish_str(app, "{\"status\":\"error\",\"message\":\"Invalid JSON\"}");
        return;
    }

    const cJSON *action = cJSON_GetObjectItem(root, "action");
    if (!action || !cJSON_IsString(action)) {
        publish_str(app, "{\"status\":\"error\",\"message\":\"Missing action\"}");
        cJSON_Delete(root);
        return;
    }

    const char *act = action->valuestring;
    ESP_LOGI(TAG, "Action: %s", act);
    cmd_msg_t cmd = {};

    if (strcmp(act, "learn") == 0) {
        cmd.action = 0;
        const cJSON *timeout = cJSON_GetObjectItem(root, "timeout");
        cmd.timeout_ms = (timeout && cJSON_IsNumber(timeout)) ? (uint32_t)timeout->valuedouble : 15000;
    } else if (strcmp(act, "send") == 0) {
        cmd.action = 1;
        const cJSON *protocol = cJSON_GetObjectItem(root, "protocol");
        if (!protocol || !cJSON_IsString(protocol)) {
            publish_str(app, "{\"status\":\"error\",\"message\":\"Missing protocol\"}");
            cJSON_Delete(root);
            return;
        }
        if (strcmp(protocol->valuestring, "PT2262") == 0) {
            cmd.protocol = RF_PROTOCOL_PT2262;
            const cJSON *code = cJSON_GetObjectItem(root, "code");
            if (!code || !cJSON_IsString(code)) {
                publish_str(app, "{\"status\":\"error\",\"message\":\"Missing code\"}");
                cJSON_Delete(root);
                return;
            }
            char *endp;
            long val = strtol(code->valuestring, &endp, 0);
            if (*endp != '\0' || val < 0 || val > 0xFFFF) {
                publish_str(app, "{\"status\":\"error\",\"message\":\"Invalid code format\"}");
                cJSON_Delete(root);
                return;
            }
            cmd.pt2262_code = (uint16_t)val;
        } else if (strcmp(protocol->valuestring, "RAW") == 0) {
            cmd.protocol = RF_PROTOCOL_RAW;
            const cJSON *durations = cJSON_GetObjectItem(root, "durations");
            if (!durations || !cJSON_IsArray(durations)) {
                publish_str(app, "{\"status\":\"error\",\"message\":\"Missing durations\"}");
                cJSON_Delete(root);
                return;
            }
            if (parse_durations(durations, cmd.raw_symbols, &cmd.raw_symbol_count) != 0) {
                publish_str(app, "{\"status\":\"error\",\"message\":\"Invalid durations format\"}");
                cJSON_Delete(root);
                return;
            }
        } else {
            char resp[128];
            snprintf(resp, sizeof(resp),
                "{\"status\":\"error\",\"message\":\"Unknown protocol: %s\"}", protocol->valuestring);
            publish_str(app, resp);
            cJSON_Delete(root);
            return;
        }
    } else if (strcmp(act, "status") == 0) {
        cmd.action = 2;
    } else {
        char resp[128];
        snprintf(resp, sizeof(resp),
            "{\"status\":\"error\",\"message\":\"Unknown action: %s\"}", act);
        publish_str(app, resp);
        cJSON_Delete(root);
        return;
    }

    cJSON_Delete(root);
    if (xQueueSend(s_cmd_queue, &cmd, 0) != pdPASS) {
        publish_str(app, "{\"status\":\"error\",\"message\":\"Command queue busy\"}");
    }
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                                int32_t event_id, void *event_data)
{
    mqtt_app_t *app = (mqtt_app_t *)handler_args;
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT connected, subscribing to %s", app->control_topic);
        esp_mqtt_client_subscribe(event->client, app->control_topic, 1);
        publish_str(app, "{\"status\":\"online\"}");
        break;
    case MQTT_EVENT_DATA:
        ESP_LOGI(TAG, "Msg: topic=%.*s data=%.*s",
                 event->topic_len, event->topic,
                 event->data_len, event->data);
        if (strncmp(event->topic, app->control_topic, event->topic_len) == 0) {
            handle_command(app, event->data, event->data_len);
        }
        break;
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "MQTT disconnected");
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "MQTT error");
        break;
    default:
        break;
    }
}

esp_err_t mqtt_app_init(mqtt_app_t *app, rf_control_t *rf)
{
    app->rf = rf;
    app->client = NULL;
    app->control_topic = CONFIG_MQTT_GATE_TOPIC;
    app->status_topic = CONFIG_MQTT_STATUS_TOPIC;

    s_cmd_queue = xQueueCreate(2, sizeof(cmd_msg_t));
    if (!s_cmd_queue) return ESP_ERR_NO_MEM;

    BaseType_t ret = xTaskCreate(worker_task, "gate_worker", 8192, app, 5, NULL);
    if (ret != pdPASS) return ESP_ERR_NO_MEM;

    esp_mqtt_client_config_t cfg = {
        .broker = {
            .address = {
                .uri = CONFIG_MQTT_BROKER_URL,
            },
            .verification = {
                .crt_bundle_attach = esp_crt_bundle_attach,
            },
        },
        .credentials = {
            .username = CONFIG_MQTT_USERNAME,
            .authentication = {
                .password = CONFIG_MQTT_PASSWORD,
            },
        },
    };

    esp_mqtt_client_handle_t client = esp_mqtt_client_init(&cfg);
    if (!client) return ESP_FAIL;

    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler, app);
    app->client = client;
    return ESP_OK;
}

esp_err_t mqtt_app_start(mqtt_app_t *app)
{
    if (!app->client) return ESP_ERR_INVALID_STATE;
    return esp_mqtt_client_start(app->client);
}

esp_err_t mqtt_app_publish_status(mqtt_app_t *app, const char *status)
{
    return publish_str(app, status);
}
