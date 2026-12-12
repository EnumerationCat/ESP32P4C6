/**
 * @file iot_tcp_cam_pull_service.h
 * @brief IoT TCP 摄像头接收服务: 连接服务器订阅端口, 接收 JPEG 帧并解码为 RGB565
 *
 * 数据来源是另一台 ESP32-CAM 推给服务器的 [4字节大端长度][JPEG] 帧,
 * 服务器(gateway)通过订阅端口 14668 转发给本机:
 *   客户端发 "AUTH <token>\n" -> 服务端回 "OK\n" -> 服务端发 [4B len][JPEG],
 *   无新帧时每 2 秒发 4 字节 0 心跳。
 *
 * 解码后的整屏 RGB565 缓冲通过 ready/disp 双缓冲交给页面显示。
 */

#ifndef __IOT_TCP_CAM_PULL_SERVICE_H
#define __IOT_TCP_CAM_PULL_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

/* 与服务器 gateway.env 的 GW_SUB_PORT / GW_SUB_TOKEN 保持同步 */
#define IOT_TCP_CAM_PULL_SERVER_IP    "43.143.69.246"
#define IOT_TCP_CAM_PULL_SERVER_PORT  14668
#define IOT_TCP_CAM_PULL_TOKEN        "c64df15a2e35620d85f91570ba458d4d"

typedef enum
{
    IOT_TCP_CAM_PULL_OFF = 0,    /* 服务未启动 */
    IOT_TCP_CAM_PULL_CONNECTING, /* 正在连接/认证 */
    IOT_TCP_CAM_PULL_STREAMING,  /* 正在出帧 */
    IOT_TCP_CAM_PULL_NO_SIGNAL,  /* 已连上服务器, 但摄像头没有推流(只收到心跳) */
    IOT_TCP_CAM_PULL_ERROR,      /* 连接失败/断开, 等待重试 */
} iot_tcp_cam_pull_state_t;

/**
 * @brief       启动接收任务(幂等; 显示缓冲只在首次分配)
 * @retval      true:已启动
 */
bool iot_tcp_cam_pull_start(void);

/**
 * @brief       停止接收任务并关闭连接(解码器与显示缓冲保留复用)
 */
void iot_tcp_cam_pull_stop(void);

/**
 * @brief       完全释放解码器与所有缓冲(仅在页面真正销毁时调用;
 *              普通暂停/恢复不要调用, 否则又回到每次重建解码器的开销与泄漏)
 */
void iot_tcp_cam_pull_release(void);

/**
 * @brief       取最新整屏帧(显示端调用)
 * @retval      RGB565 整屏缓冲指针; NULL=暂无新帧
 */
const void *iot_tcp_cam_pull_take_frame(void);

/**
 * @brief       查询当前连接状态
 */
iot_tcp_cam_pull_state_t iot_tcp_cam_pull_state(void);

#endif /* __IOT_TCP_CAM_PULL_SERVICE_H */
