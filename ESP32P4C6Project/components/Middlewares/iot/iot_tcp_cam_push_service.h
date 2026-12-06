/**
 * @file iot_tcp_cam_push_service.h
 * @brief 本地摄像头推流服务: 把 MIPI 摄像头画面硬件 JPEG 编码后推到服务器
 *
 * 数据通路:
 *   camera_stream_service 每采集一帧回调(采集任务上下文) -> 节流到 FPS ->
 *   memcpy 到编码输入缓冲 -> 推送任务硬件编码 -> TCP 发送 [4字节大端长度][JPEG]。
 *
 * 协议(服务器网关 14569):
 *   客户端: "AUTH <token>\n" -> 服务端回 "OK\n" -> 循环发帧。
 *   网关把帧转成 MJPEG, 网页经 nginx /p4cam 显示在设备页。
 *
 * 只在相机页打开期间由页面启动; 停止时先注销帧回调, 再停任务。
 */

#ifndef __IOT_TCP_CAM_PUSH_SERVICE_H
#define __IOT_TCP_CAM_PUSH_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

/* 与服务器 gateway.env 的 GW_P4_TCP_PORT / GW_P4_TOKEN 保持同步 */
#define IOT_CAM_PUSH_HOST      "43.143.69.246"
#define IOT_CAM_PUSH_PORT      14569
#define IOT_CAM_PUSH_TOKEN     "d1c89a69dda44e3357ba2bdbbe687ba2"
#define IOT_CAM_PUSH_FPS       15       /* 推流帧率上限 */
#define IOT_CAM_PUSH_QUALITY   70       /* JPEG 质量 1-100 */

/**
 * @brief       启动推流(幂等; 需先 camera_service_start 成功)
 * @retval      true:已启动; false:摄像头不可用/内存不足/编码器创建失败
 */
bool iot_tcp_cam_push_start(void);

/**
 * @brief       停止推流(阻塞到任务收尾; 编码器与缓冲在任务退出时释放)
 */
void iot_tcp_cam_push_stop(void);

#endif /* __IOT_TCP_CAM_PUSH_SERVICE_H */
