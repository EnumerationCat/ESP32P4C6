/**
 * @file iot_mqtt_led_service.h
 * @brief 设备 MQTT LED 服务: 连接自建服务器 Mosquitto, 控制板载 LED
 *
 * 取代 OneNET 平台。主题(与服务器 mosquitto/acl 对应):
 *   p4/led/set    服务器 -> 设备  "1" 开 / "0" 关 / "toggle"
 *   p4/led/state  设备 -> 服务器  retained "1"/"0"
 *   p4/online     在线状态: 连接后 retained "1"; 掉线由 LWT 置 retained "0"
 *
 * 账号密码由服务器 scripts/mqtt-setup.sh 生成, 见 mosquitto/device-credentials.txt。
 */

#ifndef __IOT_MQTT_LED_SERVICE_H
#define __IOT_MQTT_LED_SERVICE_H

#include "esp_err.h"

/* 服务器 Mosquitto 地址与 p4 设备账号(与服务器 gateway/mosquitto 配置保持同步) */
#define IOT_MQTT_BROKER_URI  "mqtt://43.143.69.246:1883"
#define IOT_MQTT_USERNAME    "p4"
#define IOT_MQTT_PASSWORD    "4e8c92a6fcc18262a4942163"
#define IOT_MQTT_CLIENT_ID   "esp32p4"

#define IOT_TOPIC_LED_SET    "p4/led/set"
#define IOT_TOPIC_LED_STATE  "p4/led/state"
#define IOT_TOPIC_ONLINE     "p4/online"

/**
 * @brief       启动 MQTT 服务(幂等; 内部等待 WiFi 连上后再连接服务器)
 * @retval      ESP_OK: 启动任务已创建
 */
esp_err_t iot_mqtt_led_start(void);

/**
 * @brief       停止 MQTT 服务并释放客户端
 */
void iot_mqtt_led_stop(void);

#endif /* __IOT_MQTT_LED_SERVICE_H */
