/**
 * @file camera_event_service.h
 * @brief 摄像头异常 -> app_event 桥接
 *
 * 把 camera_stream_model 的采集异常回调翻译成 "cam_error" 事件;
 * 页面只订阅事件, 不注册回调。
 */

#ifndef CAMERA_EVENT_SERVICE_H
#define CAMERA_EVENT_SERVICE_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       注册异常桥接(幂等; 在页面初始化和相机启动之前调用)
 * @param       无
 * @retval      无
 */
void camera_event_service_init(void);

#ifdef __cplusplus
}
#endif

#endif /* CAMERA_EVENT_SERVICE_H */
