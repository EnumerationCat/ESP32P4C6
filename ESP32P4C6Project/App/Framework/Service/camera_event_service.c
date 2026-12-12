/**
 * @file camera_event_service.c
 * @brief 摄像头异常 -> app_event 桥接实现
 *
 * bridge 在采集任务上下文执行, 只投递事件, 不触碰 LVGL。
 */

#include "camera_event_service.h"
#include "app_event.h"
#include "camera_stream_model.h"

#include <stdbool.h>

/* 采集任务连续取帧失败(采集任务上下文) */
static void cam_error_bridge(void)
{
    app_event_post("cam_error", 0);
}

void camera_event_service_init(void)
{
    static bool inited = false;

    if (inited)
    {
        return;
    }

    inited = true;
    camera_stream_model_set_error_cb(cam_error_bridge);
}
