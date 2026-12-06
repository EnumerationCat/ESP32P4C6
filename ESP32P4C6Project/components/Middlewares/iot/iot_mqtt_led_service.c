/**
 * @file iot_mqtt_led_service.c
 * @brief 设备 MQTT LED 服务实现: 连接 Mosquitto, 订阅 LED 指令并回报状态
 *
 * 任务流程: 等 WiFi -> 创建 esp-mqtt 客户端并连接 -> 发布在线标志/订阅指令。
 * 断线由 esp-mqtt 自动重连; 进程只创建一次客户端。
 */

#include "iot_mqtt_led_service.h"

#include "led.h"
#include "wifi_manager.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "mqtt_client.h"

#include <stdbool.h>
#include <string.h>

static const char *TAG = "iot_mqtt";

#define IOT_WIFI_POLL_MS   1000
#define IOT_TASK_STACK     4096
#define IOT_TASK_PRIO      4

static esp_mqtt_client_handle_t s_client;
static volatile bool s_started;
static bool s_led_on;       /* 板载 LED 当前状态(软件侧镜像) */

/**
 * @brief       比较 MQTT 载荷与关键字(data 不带结尾 0)
 */
static bool payload_is(const esp_mqtt_event_handle_t ev, const char *word)
{
    size_t n = strlen(word);
    return ev->data_len == (int)n && strncmp(ev->data, word, n) == 0;
}

static void led_apply(bool on)
{
    s_led_on = on;
    if (on) {
        led_on();
    } else {
        led_off();
    }
}

static void publish_state(void)
{
    esp_mqtt_client_publish(s_client, IOT_TOPIC_LED_STATE, s_led_on ? "1" : "0", 1, 1, 1);
}

/**
 * @brief       执行 p4/led/set 指令并回报状态
 */
static void led_command(const esp_mqtt_event_handle_t ev)
{
    if (payload_is(ev, "1") || payload_is(ev, "on") || payload_is(ev, "true")) {
        led_apply(true);
    } else if (payload_is(ev, "0") || payload_is(ev, "off") || payload_is(ev, "false")) {
        led_apply(false);
    } else if (payload_is(ev, "toggle")) {
        led_apply(!s_led_on);
    } else {
        ESP_LOGW(TAG, "unknown led cmd: %.*s", ev->data_len, ev->data);
        return;
    }

    ESP_LOGI(TAG, "led %s", s_led_on ? "on" : "off");
    publish_state();
}

static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    esp_mqtt_event_handle_t ev = data;

    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "connected");
        esp_mqtt_client_publish(s_client, IOT_TOPIC_ONLINE, "1", 1, 1, 1);
        esp_mqtt_client_subscribe_single(s_client, IOT_TOPIC_LED_SET, 1);
        publish_state();
        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "disconnected, auto-reconnecting");
        break;

    case MQTT_EVENT_DATA:
        if (ev->topic_len == (int)strlen(IOT_TOPIC_LED_SET) &&
            strncmp(ev->topic, IOT_TOPIC_LED_SET, (size_t)ev->topic_len) == 0) {
            led_command(ev);
        }
        break;

    case MQTT_EVENT_ERROR:
        ESP_LOGW(TAG, "mqtt error");
        break;

    default:
        break;
    }
}

/**
 * @brief       等待 WiFi 就绪后创建并启动 MQTT 客户端
 */
static void iot_start_task(void *arg)
{
    (void)arg;

    while (!wifi_manager_is_connect()) {
        vTaskDelay(pdMS_TO_TICKS(IOT_WIFI_POLL_MS));
    }

    esp_mqtt_client_config_t cfg = {0};
    cfg.broker.address.uri                 = IOT_MQTT_BROKER_URI;
    cfg.credentials.username               = IOT_MQTT_USERNAME;
    cfg.credentials.authentication.password = IOT_MQTT_PASSWORD;
    cfg.credentials.client_id              = IOT_MQTT_CLIENT_ID;

    cfg.session.keepalive           = 30;
    cfg.session.last_will.topic     = IOT_TOPIC_ONLINE;
    cfg.session.last_will.msg       = "0";
    cfg.session.last_will.msg_len   = 1;
    cfg.session.last_will.qos       = 1;
    cfg.session.last_will.retain    = 1;

    cfg.network.reconnect_timeout_ms = 5000;
    cfg.network.timeout_ms           = 5000;

    s_client = esp_mqtt_client_init(&cfg);
    if (s_client == NULL) {
        ESP_LOGE(TAG, "client init failed");
        s_started = false;
        vTaskDelete(NULL);
        return;
    }

    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    if (esp_mqtt_client_start(s_client) != ESP_OK) {
        ESP_LOGE(TAG, "client start failed");
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
        s_started = false;
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "client started (%s)", IOT_MQTT_BROKER_URI);
    vTaskDelete(NULL);
}

esp_err_t iot_mqtt_led_start(void)
{
    if (s_started) {
        return ESP_OK;
    }
    s_started = true;

    if (xTaskCreate(iot_start_task, "iot_mqtt", IOT_TASK_STACK, NULL,
                    IOT_TASK_PRIO, NULL) != pdPASS) {
        s_started = false;
        return ESP_FAIL;
    }
    return ESP_OK;
}

void iot_mqtt_led_stop(void)
{
    if (s_client != NULL) {
        esp_mqtt_client_stop(s_client);
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
    }
    s_started = false;
}
